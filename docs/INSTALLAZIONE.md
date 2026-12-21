# Installazione, compilazione e flash

Questa guida usa Linux. Il progetto compila con **ESP-IDF v5.3.2** per ESP32-S3.

## 1. Installare ESP-IDF (una volta sola)

```bash
mkdir -p ~/esp && cd ~/esp
git clone -b v5.3.2 --recursive https://github.com/espressif/esp-idf.git
```

Gli strumenti di compilazione si installano in `~/esp/tools`, mentre l'ambiente Python vive dentro il progetto, nella cartella `env/` (ignorata da git). Dopo aver scaricato il progetto (punto 2) esegui, dalla sua cartella:

```bash
export IDF_TOOLS_PATH="$HOME/esp/tools"
export IDF_PYTHON_ENV_PATH="$PWD/env"
~/esp/esp-idf/install.sh esp32s3
```

Per usare la porta USB senza `sudo` aggiungi il tuo utente al gruppo `dialout`, poi esci e rientra nella sessione:

```bash
sudo usermod -aG dialout "$USER"
```

## 2. Scaricare il progetto

```bash
git clone https://github.com/turiliffiu/termostato-esp32.git
cd termostato-esp32
```

## 3. Credenziali iniziali

```bash
cp include/config.h.example include/config.h
nano include/config.h
```

Il file `include/config.h` è ignorato da git e **non va mai committato**.

| Macro | Significato |
|---|---|
| `CFG_WIFI_SSID`, `CFG_WIFI_PASSWORD` | Rete WiFi a 2,4 GHz |
| `CFG_MQTT_HOST`, `CFG_MQTT_PORT` | Indirizzo e porta del broker MQTT |
| `CFG_MQTT_USER`, `CFG_MQTT_PASSWORD` | Utente MQTT |
| `CFG_ADMIN_PASSWORD` | Password iniziale dell'interfaccia web (utente `admin`, minimo 8 caratteri) |
| `CFG_AP_PASSWORD` | Password della rete di recupero `Termostato-Setup` (minimo 8 caratteri) |

Questi valori servono solo come punto di partenza: dopo il primo salvataggio dalla pagina web contano quelli in memoria NVS.

## 4. Compilare

```bash
source activate-idf.sh
idf.py set-target esp32s3
idf.py build
```

Alla prima compilazione il component manager scarica LVGL e MicroLink in `managed_components/` (serve Internet). La versione del firmware deriva da `git describe` e compare all'avvio nel log come `App version`; un suffisso `-dirty` indica modifiche non committate.

## 5. Caricare sulla scheda e leggere il log

```bash
idf.py -p /dev/ttyACM0 flash monitor
```

Per uscire dal monitor premi `Ctrl+]`. Nel log cerca la riga `wifi: connesso, IP ...`: è l'indirizzo con cui aprire la pagina web sulla porta 8080.

## 6. Modificare le opzioni di configurazione

Le opzioni di sistema stanno in `sdkconfig.defaults`. Il file `sdkconfig` generato non viene riscritto se contiene già un simbolo: dopo aver cambiato `sdkconfig.defaults` rigenera tutto con

```bash
rm -f sdkconfig && idf.py set-target esp32s3
idf.py build
```

L'operazione richiede qualche minuto. Le credenziali non si perdono: stanno in `include/config.h`.

## 7. Azzerare la scheda

```bash
idf.py -p /dev/ttyACM0 erase-flash
```

Cancella tutta la memoria, comprese le impostazioni salvate in NVS (rete, password, Tailscale). Dopo la cancellazione bisogna caricare di nuovo il firmware. È anche l'unico modo per recuperare una password amministratore dimenticata.
