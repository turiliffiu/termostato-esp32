# Sicurezza

Il termostato è pensato per un uso domestico. Questa pagina descrive cosa è protetto, cosa no e quali regole seguire.

## Credenziali

- Le credenziali iniziali stanno solo in `include/config.h`, che è **ignorato da git**. Non vanno mai committate.
- Le credenziali sono compilate nel file binario del firmware: **non condividere i binari compilati** e non pubblicare la cartella `build/`.
- Mai `git add .`: aggiungi i file per percorso esplicito e controlla che `include/config.h` non sia in stage.
- Il firmware non scrive password o chiavi nei log: stampa solo SSID e indirizzo del broker.

## Interfaccia web

- Accesso con **HTTP Basic**, utente `admin`, password di almeno 8 caratteri.
- La password è salvata come **hash SHA-256 con salt, iterato 10000 volte**, in memoria NVS. È modificabile dalla pagina `/password`.
- Dopo **5 tentativi errati** l'accesso è bloccato per 60 secondi.
- Le richieste di modifica accettano solo `application/json`.
- Sulla rete locale l'autenticazione HTTP Basic viaggia in chiaro: usa l'indirizzo Tailscale quando accedi da una rete non fidata.

## Memoria della scheda

La memoria NVS non è cifrata. Chi ha accesso fisico alla scheda può leggere password WiFi e MQTT. È un compromesso accettato per l'uso domestico.

## Password dimenticata

Se perdi la password amministratore l'unico recupero è azzerare la scheda:

```bash
idf.py -p /dev/ttyACM0 erase-flash
```

La cancellazione elimina anche tutte le altre impostazioni salvate. Dopo averla eseguita carica di nuovo il firmware e riconfigura la scheda.

## Rete di recupero

Se il WiFi non si collega entro 60 secondi la scheda apre la rete `Termostato-Setup`, protetta dalla password `CFG_AP_PASSWORD` (minimo 8 caratteri). Usa una password diversa da quella di amministrazione.

## MQTT

- Usa un **utente dedicato non amministratore** per la scheda.
- Facoltativamente limita l'utente ai soli topic del termostato con un file ACL (vedi [HOME_ASSISTANT.md](HOME_ASSISTANT.md)).

## Tailscale

- Usa chiavi di autenticazione **monouso**, non riutilizzabili, non effimere e con scadenza breve.
- La chiave si incolla solo nel campo della pagina `/tailscale`, mai in file, messaggi o repository. Dopo il primo collegamento la scheda la cancella.
- Dopo aver usato "Dimentica questo dispositivo", elimina il vecchio nodo dalla console Tailscale.
- Revoca le chiavi di prova che non servono più.

## Sicurezza di funzionamento

- Il relè è spento all'avvio e se il sensore non risponde.
- Il controllo gira in un task indipendente da display, rete, MQTT, web e Tailscale.
- Un watchdog di 10 secondi riavvia la scheda se il controllo si blocca.

## Segnalare un problema

Se trovi una vulnerabilità non aprire un'issue pubblica: contatta direttamente l'autore.
