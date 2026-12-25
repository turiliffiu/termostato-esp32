# Changelog

Tutte le modifiche rilevanti del progetto. Formato ispirato a [Keep a Changelog](https://keepachangelog.com/it/1.1.0/). Le versioni corrispondono ai tag git.

## [Non rilasciato]

## [v0.11.1-tailscale] - 2026-12-25

### Aggiunto
- `README.md`, licenza MIT e documentazione in `docs/`.
- Note tecniche di sviluppo in `docs/NOTE_TECNICHE.md`.
- Task `mqtt_prime` e funzione `tailscale_mgr_prime_peer()`: con un broker MQTT sulla tailnet (indirizzo `100.x`) preparano la sessione WireGuard prima di ogni tentativo di connessione, finché MQTT non è connesso.

### Corretto
- Il client MQTT non riusciva a collegarsi a un broker raggiungibile solo via Tailscale (`select() timeout`): MicroLink crea la sessione WireGuard con un nodo solo quando è l'altro a iniziare o quando si usa la sua API TCP, e i socket normali non la attivano.
- Regione DERP di casa impostata a 4 (Francoforte) invece della 9 (Dallas): MicroLink apre un solo collegamento DERP e i pacchetti via relay arrivano solo ai nodi della stessa regione.

### Verificato su hardware
- Scheda collegata a un broker Mosquitto su un PC Windows in un'altra casa, via tailnet: MQTT connesso circa 24 s dopo l'avvio.

## [v0.11.0-tailscale] - 2026-12-21

### Aggiunto
- Tailscale (libreria MicroLink) attivabile e configurabile dalla pagina web `/tailscale`.
- La chiave di autenticazione viene cancellata dalla memoria dopo il primo collegamento.
- Funzione "Dimentica questo dispositivo" per rientrare nella tailnet con un nodo nuovo.
- API `GET/POST /api/tailscale` e `POST /api/tailscale/forget`.

### Modificato
- Buffer WiFi e lwIP allocati in PSRAM per lasciare RAM interna ai contesti TLS di MicroLink.
- Socket lwIP portati da 10 a 16, per evitare l'errore `httpd_accept_conn` del web server.
- Gestori di URI del web server portati a 20.
- MicroLink fissato a un commit preciso.

### Verificato su hardware
- Collegamento DERP, riconnessione automatica dopo la caduta del long-poll e rientro senza chiave dopo un riavvio.
- La regolazione non subisce effetti da Tailscale: cadenza delle letture invariata.

## [v0.10.0-webui-password] - 2026-12-20

### Aggiunto
- Cambio della password amministratore dalla pagina `/password`, salvata come hash SHA-256 con salt in NVS.

## [v0.9.0-webui-network] - 2026-12-20

### Aggiunto
- Pagina `/network`: configurazione di WiFi e MQTT dal browser, con riavvio e ripristino dei valori di `config.h`.

## [v0.8.0-ap-recupero] - 2026-12-20

### Aggiunto
- Rete di recupero `Termostato-Setup`, attivata dopo 60 s senza WiFi.

### Modificato
- Limite delle intestazioni HTTP portato a 1024 byte.

### Note
- Lo spegnimento automatico della rete di recupero non è ancora stato provato su hardware.

## [v0.7.0-webui-settings] - 2026-12-20

### Aggiunto
- Pagina `/settings` per modificare i valori del termostato.
- API `/api/config` con validazione dei valori; le richieste accettano solo JSON.

## [v0.6.0-webui-status] - 2026-12-20

### Aggiunto
- Pagina web di stato in sola lettura sulla porta 8080, con accesso `admin` e blocco dopo 5 tentativi errati.

## [v0.5.0-netsettings] - 2026-12-20

### Aggiunto
- Impostazioni di rete in NVS (componente `net_settings`); i valori di `config.h` diventano quelli iniziali.
- Indicatore `stack_min` nel log.

### Modificato
- Stack del task principale portato a 8 KB.

## [v0.4.0-display] - 2026-12-20

### Aggiunto
- Display con stato della rete e allarme di sensore guasto.

## [v0.3.0-mqtt] - 2026-12-20

### Aggiunto
- WiFi e integrazione MQTT con Home Assistant: entità `climate`, comandi, rifiuto dei valori fuori limite, salvataggio in NVS.

### Verificato su hardware
- Collegamento al broker, comandi da Home Assistant e salvataggio dei valori.

## [v0.2.0-core] - 2026-12-20

### Aggiunto
- Nucleo del termostato: logica GOLD (COMFORT, ECO, MANUAL con isteresi), comando del relè, display e gestione del sensore guasto.

### Verificato su hardware
- Regolazione, spegnimento del relè e recupero automatico con sensore guasto.

## [v0.1.0-hw] - 2026-12-20

### Aggiunto
- Base hardware verificata: sensore AHT10 e display OLED su bus I2C condiviso.
- Tabella delle partizioni per flash da 16 MB con due slot OTA.
