# Tailscale: accesso remoto

Il firmware integra [MicroLink](https://github.com/CamM2325/microlink), un client Tailscale per ESP32. Con Tailscale attivo la scheda entra nella tua tailnet e l'interfaccia web è raggiungibile anche da fuori casa, con traffico cifrato da WireGuard. Il servizio è **facoltativo**: la regolazione non ne dipende in nessun modo.

## Attivazione

1. Nella console di amministrazione di Tailscale vai in *Settings → Keys* e genera una chiave di autenticazione con queste opzioni:
   - **non riutilizzabile** (monouso)
   - **non effimera**
   - scadenza breve (ad esempio 1 giorno)
   - senza tag
2. Apri la pagina `/tailscale` dell'interfaccia web della scheda.
3. Abilita il servizio, scegli il nome del nodo (di default `termostato`) e incolla la chiave nel campo dedicato. **La chiave si inserisce solo lì.**
4. Salva e riavvia. Circa 16 secondi dopo l'avvio la scheda è nella tailnet.
5. Dalla pagina `/tailscale` o dal log leggi l'indirizzo VPN assegnato.

Dopo il primo collegamento riuscito la chiave viene **cancellata dalla memoria della scheda**. Nei riavvii successivi la scheda rientra con le chiavi del nodo, senza bisogno di una nuova chiave.

## Stati

| Stato | Significato |
|---|---|
| `non_avviato` | Servizio non avviato |
| `inattivo` | Servizio disabilitato |
| `attesa_wifi` | In attesa che il WiFi abbia un IP stabile |
| `connessione` | Collegamento al server di controllo |
| `registrazione` | Registrazione del nodo |
| `connesso` | Nella tailnet |
| `riconnessione` | Collegamento perso, nuovo tentativo in corso |
| `errore` | Errore generico |
| `chiave_rifiutata` | La chiave non è valida o è già stata usata |
| `login_richiesto` | Serve una chiave nuova |

La caduta del collegamento al server di controllo (osservata circa ogni minuto) si risolve da sola in pochi secondi e non influisce sul termostato.

## Dimenticare il dispositivo

Il pulsante "Dimentica questo dispositivo" imposta un contrassegno: al riavvio successivo la scheda cancella le chiavi e i dati dei peer, e resta in `login_richiesto` finché non inserisci una chiave nuova. Il vecchio nodo **va eliminato a mano** dalla console Tailscale; altrimenti il nuovo nodo prende il suffisso `-1`.

## Broker MQTT sulla tailnet

Il termostato può collegarsi a un broker MQTT raggiungibile solo via Tailscale: basta inserire il suo indirizzo `100.x.y.z` come "Broker MQTT" nella pagina `/network`. Due particolarità di MicroLink da conoscere:

- **Sessione WireGuard su richiesta.** MicroLink crea la sessione con un altro nodo solo quando è l'altro nodo a iniziare o quando si usa la sua API TCP/UDP. Il client MQTT usa socket normali e non la attiva: il pacchetto entra nel tunnel senza sessione e si perde (`select() timeout`). Per questo, con un broker `100.x`, il task `mqtt_prime` apre e chiude ogni 5 secondi una connessione con l'API di MicroLink, finché MQTT non è connesso.
- **Regione DERP.** MicroLink apre un solo collegamento DERP, quello della regione di casa, e non misura la latenza. I nodi con cui la scheda parla tramite relay devono trovarsi nella stessa regione, altrimenti i pacchetti non arrivano. Nel firmware è impostata a 4 (Francoforte); per un'altra zona si cambia `CONFIG_ML_DERP_REGION` in `sdkconfig.defaults` (e in `sdkconfig`, se esiste già).

Provato su hardware: scheda in una casa, broker Mosquitto su un PC Windows in un'altra, nella stessa tailnet. MQTT connesso circa 24 secondi dopo l'avvio.

Se il broker gira su Windows: Tailscale deve restare collegato anche senza utente connesso (`tailscale set --unattended`), e il file delle password deve essere leggibile dall'utente di sistema (SYSTEM), altrimenti Mosquitto avviato come servizio o attività pianificata non parte (`Unable to open pwfile`).

## Dettagli tecnici

- MicroLink è fissato a un commit preciso in `components/tailscale_mgr/idf_component.yml`.
- Configurazione in memoria NVS (namespace `tscfg`): abilitato, nome del nodo, chiave, contrassegno "dimentica".
- Il task `tailscale` parte solo dopo che il WiFi ha un IP stabile da 5 secondi, con priorità bassa (2): il task di regolazione ha sempre la precedenza.
- Il rollback automatico di MicroLink è disattivato (`CONFIG_ML_OTA_ROLLBACK=n`): la conferma della versione dopo un aggiornamento OTA sarà gestita dal firmware del termostato, non dalla raggiungibilità della tailnet.
- La pagina di configurazione integrata di MicroLink resta spenta: sarebbe un secondo web server con una propria password.

### Opzioni di sistema necessarie

| Opzione | Perché |
|---|---|
| `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` | Sposta i buffer WiFi e lwIP in PSRAM. Senza, la RAM interna libera scende a circa 18 KB e i collegamenti TLS verso i relè DERP falliscono con `mbedtls_ssl_setup failed: -0x7f00`. Con l'opzione sono circa 62 KB. |
| `CONFIG_LWIP_MAX_SOCKETS=16` | Il valore di default (10) si esaurisce con web server, MQTT e MicroLink: il web server segnala `httpd_accept_conn: error in accept (23)`. |
| `CONFIG_MBEDTLS_HKDF_C=y` | Richiesto da MicroLink per la derivazione delle chiavi. |
| `CONFIG_ML_OTA_ROLLBACK=n` | Vedi sopra. |
| `CONFIG_ML_DERP_REGION=4` | Regione DERP di casa: Francoforte. Il valore predefinito (9, Dallas) è pensato per il Nord America. Vedi la sezione sul broker MQTT. |

## Risultati delle prove su hardware

- Collegamento alla tailnet circa 16 s dopo l'avvio.
- Lettura del sensore ogni 2,09 s, costante anche con Tailscale attivo.
- RAM interna libera stabile intorno a 62 KB per oltre 5 minuti.
- Rientro automatico dopo un riavvio senza chiave, con lo stesso nodo e lo stesso indirizzo.
- Registrazione di un nodo nuovo dopo "Dimentica questo dispositivo".

## Note

- I log di MicroLink sono molto verbosi. Si possono ridurre con le opzioni `CONFIG_ML_LOG_LEVEL*`.
- La pagina web via indirizzo VPN è cifrata da WireGuard, mentre sulla rete locale l'autenticazione HTTP Basic viaggia in chiaro.
