# Integrazione con Home Assistant

La scheda comunica con Home Assistant tramite **MQTT**. Serve un broker raggiungibile dalla scheda: gli esempi usano l'add-on **Mosquitto broker**, ma va bene qualsiasi broker MQTT.

## Cosa compare in Home Assistant

La scheda pubblica da sola i messaggi di **MQTT Discovery**: in *Impostazioni → Dispositivi e servizi → MQTT* appare il dispositivo `termostato_esp32_001` con un'entità `climate`. I preset disponibili sono `comfort`, `eco` e `manual`. I comandi fuori intervallo vengono rifiutati dal firmware.

## Topic

| Topic | Direzione | Uso |
|---|---|---|
| `termostato_esp32_001/availability` | scheda → broker | Disponibilità, anche come last will |
| `termostato_esp32_001/state` | scheda → broker | Stato completo |
| `termostato_esp32_001/cmd/mode` | broker → scheda | Comando modalità |
| `termostato_esp32_001/cmd/preset` | broker → scheda | Comando preset |
| `termostato_esp32_001/cmd/target` | broker → scheda | Comando temperatura target |
| `homeassistant/<componente>/termostato_esp32_001_<oggetto>/config` | scheda → broker | Discovery |

## Passi di configurazione

### 1. Broker

Installa l'add-on **Mosquitto broker** da *Impostazioni → Add-on → Raccolta add-on*, avvialo e attiva "Avvia all'avvio". Poi configura l'integrazione **MQTT** da *Dispositivi e servizi*.

### 2. Utente dedicato per la scheda

Con l'add-on Mosquitto gli utenti MQTT sono gli utenti di Home Assistant. Crea un utente solo per il termostato:

1. Nel profilo attiva la *Modalità avanzata*.
2. *Impostazioni → Persone → Utenti → Aggiungi utente*.
3. Nome utente `termostato`, una password lunga e unica.
4. **Non** renderlo amministratore.

Se la scheda non riesce a collegarsi e il log del broker mostra un errore di autenticazione, verifica anche l'opzione "Può accedere solo dalla rete locale" dell'utente e prova a disattivarla.

### 3. Dire alla scheda dove andare

Dalla pagina `/network` dell'interfaccia web imposta host e porta del broker, utente e password, poi salva: la scheda si riavvia e si collega.

### 4. Controllo

Dal monitor seriale devi vedere, dopo il riavvio:

```
mqtt_ha: connesso al broker
```


Subito dopo l'avvio il primo tentativo può fallire con "Host is unreachable": il client parte prima che il WiFi abbia un IP e riprova da solo. In Home Assistant l'entità `climate` risulta disponibile.

## Limitare l'utente ai soli topic del termostato (facoltativo)

Con l'add-on Mosquitto si usa un file di controllo degli accessi (ACL). **Attenzione:** quando un file ACL è attivo, il broker nega l'accesso a ogni utente che non vi compare. Prima di attivarlo elenca tutti gli utenti e i dispositivi che usano il broker (Home Assistant, altri dispositivi MQTT), altrimenti smetteranno di funzionare.

1. Nella configurazione dell'add-on imposta `customize: active: true` e `folder: mosquitto`.
2. Crea `/share/mosquitto/acl.conf` con la riga:

   ```
acl_file /share/mosquitto/accesscontrollist
   ```


3. Crea `/share/mosquitto/accesscontrollist` (senza estensione). Per l'utente del termostato le regole sono:

   ```
user termostato
topic write termostato_esp32_001/availability
topic write termostato_esp32_001/state
topic read termostato_esp32_001/cmd/mode
topic read termostato_esp32_001/cmd/preset
topic read termostato_esp32_001/cmd/target
topic write homeassistant/+/termostato_esp32_001_+/config
   ```


Nello stesso file vanno aggiunte le regole di **tutti gli altri utenti**, ad esempio `topic readwrite #` per quelli a cui vuoi lasciare accesso completo.

4. Riavvia l'add-on e controlla che la scheda e gli altri dispositivi si ricolleghino.

Per tornare indietro basta rimettere `customize: active: false` e riavviare l'add-on.

## Broker raggiunto tramite Tailscale

La scheda può entrare nella tailnet, ma il collegamento a un broker raggiungibile **solo** tramite Tailscale non è stato verificato su hardware. Per l'uso normale il broker deve stare sulla stessa rete locale della scheda.
