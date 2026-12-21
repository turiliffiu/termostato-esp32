# Termostato ESP32

Termostato per caldaia basato su **ESP32-S3**, con interfaccia web locale, integrazione **Home Assistant** via MQTT e accesso remoto opzionale tramite **Tailscale**, tutto configurabile dal browser, senza ricompilare.

![Licenza MIT](https://img.shields.io/badge/licenza-MIT-green)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.3.2-red)
![Target](https://img.shields.io/badge/target-ESP32--S3-blue)
![Versione](https://img.shields.io/badge/versione-v0.11.0--tailscale-orange)

> Evoluzione del progetto per ESP8266 (`termostato-esp`, tag `v1.2.1-esp8266`). La logica di regolazione "GOLD" è la stessa, il resto è stato riscritto per ESP32-S3 con ESP-IDF nativo.

## Indice

- [Funzioni](#funzioni)
- [Hardware](#hardware)
- [Come funziona](#come-funziona)
- [Avvio rapido](#avvio-rapido)
- [Interfaccia web](#interfaccia-web)
- [Home Assistant](#home-assistant)
- [Tailscale](#tailscale)
- [Sicurezza](#sicurezza)
- [Struttura del progetto](#struttura-del-progetto)
- [Risoluzione problemi](#risoluzione-problemi)
- [Roadmap](#roadmap)
- [Licenza](#licenza)

## Funzioni

- **Tre modalità**: COMFORT (21 °C), ECO (18 °C) e MANUAL, con isteresi configurabile (0,5 °C di default).
- **Sicurezza di funzionamento**: relè spento all'avvio, controllo indipendente da display, WiFi, MQTT, web e Tailscale; relè spento e allarme se il sensore smette di funzionare.
- **Interfaccia web locale** sulla porta 8080: stato, impostazioni del termostato, rete (WiFi e MQTT), cambio password, Tailscale.
- **Rete di recupero** `Termostato-Setup`: se il WiFi non si collega entro 60 s, la scheda apre un proprio access point per riconfigurarla dal telefono.
- **Home Assistant** tramite MQTT Discovery: un'unica entità `climate` con preset comfort, eco e manual.
- **Tailscale** (libreria MicroLink) attivabile dalla pagina web: la scheda entra nella tua tailnet e si raggiunge da fuori casa, cifrata da WireGuard.
- **Configurazione persistente** in memoria NVS: i valori in `config.h` servono solo come punto di partenza.
- **Display OLED** con temperatura, stato della caldaia, rete e allarme sensore.

<!-- Segnaposto immagini: copiare i file in docs/img/ e togliere i commenti -->
<!-- ![Pagina di stato](docs/img/web-stato.png) -->
<!-- ![Display OLED](docs/img/display.jpg) -->
<!-- ![Montaggio](docs/img/montaggio.jpg) -->

## Hardware

| Componente | Note |
|---|---|
| Scheda | ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM ottale) |
| Sensore | AHT10 su I2C, indirizzo `0x38` |
| Display | OLED SSD1306 su I2C, indirizzo `0x3C` |
| Relè | Modulo relè a 5 V, ingresso **attivo alto** |

| Segnale | Pin |
|---|---|
| I2C SDA (sensore + display, stesso bus) | GPIO 8 |
| I2C SCL (sensore + display, stesso bus) | GPIO 9 |
| Relè IN | GPIO 4 |

Sensore e display condividono lo stesso bus I2C. Per il cablaggio definitivo si consiglia una resistenza di **pull-down da circa 10 kΩ tra IN del relè e GND**, così il relè resta spento anche mentre la scheda si avvia. Dettagli in [docs/HARDWARE.md](docs/HARDWARE.md).

Nella versione attuale non c'è il joystick: la configurazione si fa dalla pagina web.

## Come funziona

```mermaid
flowchart LR
  S[Sensore AHT10] --> C[Task control<br/>logica termostato]
  C --> R[Relè caldaia<br/>GPIO 4]
  C --> D[Display OLED]
  C --- W[Interfaccia web<br/>porta 8080]
  C --- M[MQTT<br/>Home Assistant]
  W --- T[Tailscale<br/>accesso remoto]
```

Il task `control` (priorità 6) legge il sensore e comanda il relè. Non dipende da nessun altro componente: se WiFi, MQTT, web o Tailscale si bloccano, la regolazione continua. Un watchdog di 10 s riavvia la scheda se il task si ferma.

**Regolazione.** Il relè si accende se la temperatura è sotto `target − isteresi` e si spegne sopra `target + isteresi`.

| Parametro | Intervallo accettato |
|---|---|
| Temperatura COMFORT | 15 – 30 °C |
| Temperatura ECO | 10 – 25 °C |
| Temperatura MANUAL | 5 – 30 °C |
| Isteresi | 0,1 – 5 °C |
| Timeout sensore | 60 – 3600 s (predefinito 300 s) |

I valori fuori intervallo non vengono troncati: vengono rifiutati e ripristinati ai valori predefiniti.

**Sensore guasto.** Se per il tempo di timeout non arrivano letture valide, il relè viene spento e compare l'allarme `sensore=GUASTO` su display, log, web e MQTT. Quando il sensore torna a rispondere, il funzionamento riprende da solo.

## Avvio rapido

### Prerequisiti

- Linux con **ESP-IDF v5.3.2** installato in `~/esp/esp-idf` (strumenti in `~/esp/tools`).
- Una scheda ESP32-S3 N16R8 collegata via USB (di norma `/dev/ttyACM0`).
- Connessione a Internet alla prima compilazione: i componenti LVGL e MicroLink vengono scaricati dal component manager.

### Compilazione e flash

```bash
git clone https://github.com/turiliffiu/termostato-esp32.git
cd termostato-esp32

# credenziali iniziali (il file è ignorato da git: non va mai committato)
cp include/config.h.example include/config.h
nano include/config.h

# ambiente ESP-IDF con ambiente Python dedicato in ./env
source activate-idf.sh

idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

`activate-idf.sh` usa un ambiente Python locale in `env/` dentro il progetto, così non tocca l'installazione di sistema.

### Credenziali iniziali (`include/config.h`)

| Macro | Significato |
|---|---|
| `CFG_WIFI_SSID`, `CFG_WIFI_PASSWORD` | Rete WiFi a 2,4 GHz |
| `CFG_MQTT_HOST`, `CFG_MQTT_PORT` | Broker MQTT (Home Assistant) |
| `CFG_MQTT_USER`, `CFG_MQTT_PASSWORD` | Utente MQTT |
| `CFG_ADMIN_PASSWORD` | Password iniziale della pagina web (utente `admin`, minimo 8 caratteri) |
| `CFG_AP_PASSWORD` | Password della rete di recupero `Termostato-Setup` (minimo 8 caratteri) |

Al primo avvio questi valori vengono usati come predefiniti. Dopo il primo salvataggio dalla pagina web, contano quelli in memoria NVS.

### Primo accesso

1. Dal monitor seriale leggi la riga `wifi: connesso, IP ...`.
2. Apri `http://<IP-della-scheda>:8080` e accedi con utente `admin`.
3. Se il WiFi non si collega, entro 60 s compare la rete `Termostato-Setup`: collegati e apri `http://192.168.4.1:8080`.

## Interfaccia web

| Pagina | Funzione |
|---|---|
| `/` | Stato: temperatura, target, caldaia, sensore, rete |
| `/settings` | Valori del termostato (comfort, eco, manual, isteresi, timeout sensore) |
| `/network` | WiFi e MQTT; il salvataggio riavvia la scheda |
| `/password` | Cambio della password amministratore |
| `/tailscale` | Attivazione e gestione di Tailscale |

Accesso con **HTTP Basic** (utente `admin`). Dopo 5 tentativi sbagliati l'accesso è bloccato per 60 s. Le richieste di modifica accettano solo `application/json`. Le impostazioni sono disponibili anche come API: `GET/POST /api/config`, `GET/POST /api/tailscale`, `POST /api/tailscale/forget`.

<!-- ![Pagina di stato](docs/img/web-stato.png) -->

## Home Assistant

La scheda si annuncia con **MQTT Discovery** e compare come dispositivo `termostato_esp32_001` con un'entità `climate` (preset comfort, eco, manual). Serve un broker MQTT, ad esempio l'add-on Mosquitto. Si consiglia un **utente dedicato non amministratore** per la scheda.

| Topic | Direzione | Uso |
|---|---|---|
| `termostato_esp32_001/availability` | scheda → broker | Disponibilità (anche come last will) |
| `termostato_esp32_001/state` | scheda → broker | Stato completo |
| `termostato_esp32_001/cmd/mode` | broker → scheda | Comando modalità |
| `termostato_esp32_001/cmd/preset` | broker → scheda | Comando preset |
| `termostato_esp32_001/cmd/target` | broker → scheda | Comando temperatura target |
| `homeassistant/<componente>/termostato_esp32_001_<oggetto>/config` | scheda → broker | Discovery |

I comandi fuori intervallo vengono rifiutati. Dettagli e configurazione del broker in [docs/HOME_ASSISTANT.md](docs/HOME_ASSISTANT.md).

## Tailscale

L'accesso remoto usa [MicroLink](https://github.com/CamM2325/microlink), un client Tailscale per ESP32, fissato a un commit preciso nel file `components/tailscale_mgr/idf_component.yml`.

1. Nella console Tailscale crea una chiave di autenticazione **monouso**, non riutilizzabile, non effimera, con scadenza breve.
2. Apri la pagina `/tailscale`, abilita il servizio e incolla la chiave nel campo dedicato. La chiave si inserisce solo lì.
3. La scheda entra nella tailnet (circa 16 s dopo l'avvio) e la chiave viene **cancellata dalla memoria** dopo il primo collegamento.
4. La pagina web diventa raggiungibile anche dall'indirizzo VPN, con traffico cifrato da WireGuard.

**Dimentica questo dispositivo** azzera le chiavi: la scheda torna in stato `login_richiesto` finché non inserisci una chiave nuova. Il vecchio nodo va eliminato a mano dalla console Tailscale. Dettagli e problemi noti in [docs/TAILSCALE.md](docs/TAILSCALE.md).

## Sicurezza

- Le credenziali iniziali vivono solo in `include/config.h`, ignorato da git. **I file binari compilati le contengono: non vanno condivisi.**
- Password di amministratore salvata come hash SHA-256 con salt iterato in NVS. La NVS non è cifrata: accettabile in ambito domestico.
- L'autenticazione HTTP Basic sulla LAN viaggia in chiaro. Per un accesso protetto usa l'indirizzo Tailscale.
- Password amministratore dimenticata: `idf.py erase-flash` e riconfigurazione.
- Nessuna password o chiave viene scritta nei log della scheda.

Dettagli in [docs/SICUREZZA.md](docs/SICUREZZA.md).

## Struttura del progetto

| Componente | Ruolo |
|---|---|
| `main/` | Avvio e collegamento dei componenti |
| `components/thermostat` | Logica di regolazione, validazione e salvataggio dei valori (con test su host) |
| `components/relay` | Comando del relè |
| `components/aht10` | Driver del sensore |
| `components/display` | Display OLED con LVGL |
| `components/wifi_manager` | WiFi in modalità STA con rete di recupero |
| `components/net_settings` | Impostazioni di rete in NVS |
| `components/mqtt_ha` | Client MQTT e Home Assistant Discovery |
| `components/web_ui` | Web server e pagine HTML |
| `components/auth_store` | Password amministratore (hash in NVS) |
| `components/tailscale_mgr` | Integrazione Tailscale |

Partizioni (flash 16 MB): `nvs`, `otadata`, `phy_init`, due slot applicativi da 3 MB (`ota_0`, `ota_1`) e un'area `storage` da 2 MB.

Note tecniche di sviluppo, problemi incontrati e prove su hardware: [docs/NOTE_TECNICHE.md](docs/NOTE_TECNICHE.md).

## Risoluzione problemi

- **"Host is unreachable" per MQTT subito dopo l'avvio**: normale, il client parte prima che il WiFi abbia un IP e riprova da solo.
- **Modifiche a `sdkconfig.defaults` ignorate**: i valori si riapplicano solo se `sdkconfig` non contiene già il simbolo. Esegui `rm -f sdkconfig && idf.py set-target esp32s3` e ricompila (richiede qualche minuto).
- **Accesso bloccato dopo troppi tentativi**: attendi 60 s.
- **Tailscale in `login_richiesto`**: inserisci una nuova chiave dalla pagina `/tailscale`.

## Roadmap

- Utente MQTT dedicato con permessi limitati ai soli topic del termostato.
- Avvio di MQTT solo dopo che il WiFi ha un IP.
- Aggiornamento del firmware (OTA) dalla pagina web.
- Portale captive per la rete di recupero.
- Verifica su hardware dello spegnimento automatico della rete di recupero.

Cronologia delle versioni in [CHANGELOG.md](CHANGELOG.md).

## Licenza

Il codice di questo repository è rilasciato con licenza [MIT](LICENSE). Le librerie esterne (ESP-IDF, LVGL, MicroLink e altre) mantengono le loro licenze.

---

Realizzato da Salvatore Teodoro Gulisano.
