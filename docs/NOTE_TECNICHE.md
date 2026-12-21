# Termostato ESP32 — note tecniche (stato v0.11.0-tailscale)

Repo: github.com/turiliffiu/termostato-esp32 — ultimo tag firmware `v0.11.0-tailscale`; `main` include anche la documentazione (README, docs/, CHANGELOG, licenza MIT).
Hardware: ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM ottale), ESP-IDF v5.3.2 nativo.
Ultimo aggiornamento: 21 dic 2026.

## 1. Cosa fa il firmware

- Logica GOLD: COMFORT 21 / ECO 18 / MANUAL, isteresi 0,5. Relè ON se T < target − isteresi, OFF se T > target + isteresi.
- Intervalli accettati: comfort 15–30, eco 10–25, manual 5–30, isteresi 0,1–5, timeout sensore 60–3600 s. `thermo_config_sanitize` RIPORTA ai default i valori fuori intervallo (non li limita).
- Sicurezza: il relè è inizializzato per primo all'avvio (OFF). Il task `control` (priorità 6, stack 6144) è indipendente da display, WiFi, MQTT, web e Tailscale. Task WDT 10 s con panic. Sensore guasto ⇒ relè OFF + `sensore=GUASTO`, recupero automatico.
- Web UI locale (porta 8080, autenticazione HTTP Basic utente `admin`): stato, `/settings`, `/network` (WiFi + MQTT), `/password`, `/tailscale`. Rete di recupero `Termostato-Setup` (APSTA, 192.168.4.1:8080) dopo 60 s senza WiFi.
- Home Assistant via MQTT Discovery: entità `climate` unica (preset comfort/eco/manual), dispositivo `termostato_esp32_001`.
- Tailscale tramite MicroLink, configurabile da `/tailscale`.

## 2. Pin e hardware

- I2C: SDA=GPIO8, SCL=GPIO9 (AHT10 0x38 e OLED SSD1306 0x3C in serie sullo stesso bus).
- Relè: IN=GPIO4, attivo alto. Da fare: pull-down ~10 kΩ tra IN e GND nel cablaggio definitivo.
- Joystick: nella v1 non c'è (configurazione dalla pagina web).

## 3. Integrazione Tailscale (MicroLink)

- Libreria: CamM2325/microlink fissata al commit `ebfd26ac770422f84492756efc298a11363d0f30` (= v2.3.0-5, quello provato nello spike). Scaricata dal component manager in `managed_components/` (ignorata da git).
- Componente `tailscale_mgr`: configurazione in NVS (namespace `tscfg`: abilitato, nome nodo, chiave, flag "dimentica"). Task `tailscale` (stack 6144, priorità 2) avviato solo dopo che il WiFi ha un IP stabile da 5 s.
- `microlink_init` conserva i PUNTATORI alle stringhe di configurazione: i buffer (nome, chiave) devono restare validi finché MicroLink gira. Per questo sono statici.
- La chiave di autenticazione si inserisce SOLO nel campo password della pagina `/tailscale`. Dopo il primo collegamento viene cancellata dalla NVS (`ERASE_KEY_AFTER_JOIN=1`); il rientro avviene con le chiavi del nodo.
- "Dimentica questo dispositivo": imposta un flag, al riavvio chiama `microlink_factory_reset()` (cancella chiavi e peer in NVS). Il nodo torna in `login_richiesto` finché non si inserisce una chiave nuova. Il vecchio nodo va eliminato a mano dalla console Tailscale, altrimenti il nuovo prende il suffisso `-1`.
- `ML_OTA_ROLLBACK=n`: il rollback automatico di MicroLink riporterebbe indietro un firmware OTA che non raggiunge la tailnet. La conferma della versione dopo un OTA sarà gestita da noi.
- La config HTTP di MicroLink (`CONFIG_ML_ENABLE_CONFIG_HTTPD`) resta spenta: è un secondo server con una sua password.

## 4. Problemi incontrati e soluzioni

1. **DERP/TLS falliva con `mbedtls_ssl_setup failed: -0x7f00`.** mbedTLS alloca solo da RAM interna (`MBEDTLS_INTERNAL_MEM_ALLOC=y`) e `heap_int` era circa 18 KB. Soluzione: `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` (buffer WiFi/LwIP in PSRAM). Risultato: `heap_int` ≈ 62 KB stabile, DERP connesso in circa 15 s.
2. **`httpd_accept_conn: error in accept (23)`** ogni 15–20 s: sockets LwIP esauriti (default 10). Soluzione: `CONFIG_LWIP_MAX_SOCKETS=16`. Dopo la modifica l'errore non compare più (restano solo `recv/send : 104`, cioè il browser che chiude la connessione).
3. `CONFIG_MBEDTLS_HKDF_C=y` necessario a MicroLink.
4. `max_uri_handlers` del web server portato da 16 a 20; `CONFIG_HTTPD_MAX_REQ_HDR_LEN=1024`; stack del main task 8192.
5. Le `sdkconfig.defaults` non si riapplicano se `sdkconfig` ha già il simbolo: `rm -f sdkconfig && idf.py set-target esp32s3` (qualche minuto). Le credenziali stanno in `include/config.h`, ignorato da git, e non si perdono.
6. I log di MicroLink sono molto verbosi (DERPMap, MapResponse): riducibili con `CONFIG_ML_LOG_LEVEL*` in futuro.

Non applicate (non servite finora): `MBEDTLS_EXTERNAL_MEM_ALLOC`, buffer TCP 32 KB, AMPDU off, WDT 30 s.

## 5. Risultati dei test su hardware

- Con Tailscale disattivato: nessuna regressione, `stack_min` del main ≈ 5200.
- Con Tailscale attivo: connesso in circa 16 s dall'avvio, `T=` ogni 2,09 s costante, MQTT ok, `stack_min` del task `tailscale` ≈ 3850, `heap_int` ≈ 62 KB piatto per oltre 5 minuti.
- Caduta del long-poll verso il controllo: riconnessione automatica in circa 5 s senza effetti sul termostato.
- Nodo nuovo con chiave fresca dopo "Dimentica": registrazione ok, chiave rimossa dalla NVS, nuovo IP VPN.
- Riavvio senza chiave: rientro automatico con lo stesso nodo e lo stesso IP.
- Pagina web raggiungibile anche dall'IP VPN (WireGuard), con autenticazione.

## 6. Regole di sicurezza del progetto

- Mai incollare in chat chiavi Tailscale, password WiFi/MQTT/admin/AP. Vanno solo in file locali ignorati da git (`include/config.h`) o nei form web.
- I binari compilati contengono le credenziali: non vanno condivisi.
- Mai `git add .`: si aggiungono file per percorso esplicito e si controlla che `include/config.h` non sia in stage.
- Chiave Tailscale per i test: monouso, non riutilizzabile, non effimera, scadenza 1 giorno, senza tag.
- Autenticazione HTTP Basic in chiaro sulla LAN; via IP VPN è cifrata da WireGuard. La NVS non è cifrata (accettabile in ambito domestico).
- Password admin dimenticata: `idf.py erase-flash`.

## 7. Da fare

- Utente MQTT dedicato `termostato` su Home Assistant di casa (non amministratore): creato. Da confermare nel log dell'add-on Mosquitto che la scheda lo usi, poi aggiornare `include/config.h`. ACL facoltativa: regole pronte in `docs/HOME_ASSISTANT.md`, ma con l'ACL attiva vanno elencati tutti gli utenti del broker, quindi per ora non è attivata.
- Pull-down ~10 kΩ sul relè prima dell'installazione definitiva.
- Avviare MQTT solo dopo che il WiFi ha un IP (oggi il primo tentativo fallisce con "Host is unreachable" e riparte da solo).
- OTA da pagina web (con conferma della versione gestita da noi).
- Portale captive per la rete di recupero (serve un server DNS).
- Verificare `ap_stop` su hardware.
- Eliminare il vecchio dispositivo ESP8266 da Home Assistant quando non serve più.
- Verificare dalla console Tailscale: un solo nodo `termostato-esp32` online, nodi duplicati o offline eliminati, chiavi di prova e dello spike revocate.
- Prova del broker sull'Home Assistant remoto (raggiungibile via tailnet): installare Mosquitto in loco e verificare dalla scheda il collegamento MQTT attraverso la VPN. Mai provato su hardware: nella prova fatta la porta 1883 era raggiungibile dal portatile, ma il server poi non ha più risposto.
- Foto e schermate in `docs/img/` e relativi riferimenti nel README.

## 8. Documentazione nel repository

Su `main` (merge `docs/readme`):
- `README.md` (italiano), `LICENSE` (MIT), `CHANGELOG.md` (dai tag, formato Keep a Changelog).
- `docs/HARDWARE.md`, `docs/INSTALLAZIONE.md`, `docs/HOME_ASSISTANT.md`, `docs/TAILSCALE.md`, `docs/SICUREZZA.md`.
- `docs/NOTE_TECNICHE.md`: copia di queste note.
- Il repository è privato; i documenti non contengono indirizzi IP reali né credenziali, così sono pronti per una pubblicazione.
- Nessun tag nuovo per le sole modifiche ai documenti: il nome di versione del firmware deriva da `git describe` e non deve cambiare senza modifiche al codice.

## 9. Lezioni di metodo

- Nei comandi `cat << 'EOF'` consegnati in chat, i blocchi di codice interni senza etichetta (tre apici da soli) possono sparire all'incolla. Dopo la creazione dei file si contano le fence con `grep -c` e si correggono con uno script Python che non contiene tre apici scritti per esteso.
- Dopo ogni creazione di file si controllano: righe, numero di titoli, ultima riga, `EOF` rimasti, dati sensibili.
- Il push da una shell senza ambiente attivo chiede utente e password perché `gh` sta in `env/`: prima `source activate-idf.sh`.
