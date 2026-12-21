# Hardware e cablaggio

## Componenti

| Componente | Note |
|---|---|
| Scheda | ESP32-S3 N16R8: 16 MB di flash, 8 MB di PSRAM ottale |
| Sensore | AHT10 (temperatura e umidità) su I2C, indirizzo `0x38` |
| Display | OLED SSD1306 su I2C, indirizzo `0x3C` |
| Relè | Modulo relè a 5 V con ingresso **attivo alto** |
| Alimentazione | USB della scheda o alimentatore 5 V |

## Collegamenti

| Segnale | Pin della scheda | Collegato a |
|---|---|---|
| I2C SDA | GPIO 8 | SDA del sensore e del display |
| I2C SCL | GPIO 9 | SCL del sensore e del display |
| Relè IN | GPIO 4 | Ingresso IN del modulo relè |

```
ESP32-S3
  GPIO 8 (SDA) ---+--- SDA AHT10 --- SDA OLED
  GPIO 9 (SCL) ---+--- SCL AHT10 --- SCL OLED
  3V3 ---------------- VCC AHT10 e OLED (verifica i dati del tuo modulo)
  GND ---------------- GND comune
  GPIO 4 ------------- IN modulo relè (+ pull-down da 10 kΩ verso GND)
  5V ----------------- VCC modulo relè
```


Sensore e display condividono lo stesso bus I2C: in pratica si collega il display dopo il sensore, sugli stessi due fili. Gli indirizzi sono diversi (`0x38` e `0x3C`), quindi non ci sono conflitti. Il firmware abilita i pull-up interni di GPIO 8 e 9.

## Relè

- Il relè è **attivo alto**: GPIO 4 a livello alto significa caldaia accesa.
- Il firmware inizializza il relè per primo all'avvio, a livello basso (spento).
- Durante il reset e il caricamento del firmware il pin può restare per un breve momento in alta impedenza. Per il cablaggio definitivo aggiungi una **resistenza di pull-down da circa 10 kΩ tra IN e GND**, così il relè resta spento in ogni situazione.
- Nelle prove il modulo è stato pilotato direttamente dal GPIO 4 a 3,3 V. Se il tuo modulo non commuta in modo affidabile con questo livello, usa un transistor o un modulo con ingresso a 3,3 V.

## Collegamento alla caldaia

Il relè deve solo chiudere il contatto del termostato della caldaia (di norma un contatto a bassa tensione). Collega i due morsetti del termostato della caldaia ai terminali **COM** e **NO** (normalmente aperto) del relè: a relè spento la caldaia è spenta. Verifica sul manuale della tua caldaia quali sono i morsetti del termostato.

> **Attenzione.** Se il tuo impianto richiede di commutare la tensione di rete, fai eseguire il collegamento a una persona qualificata. Non esporre mai parti a 230 V nello stesso contenitore dei circuiti a bassa tensione senza adeguate separazioni e protezioni.

## Foto

Segnaposto per le immagini del montaggio. Copiare i file in `docs/img/` e togliere i commenti.

<!-- ![Montaggio](img/montaggio.jpg) -->
<!-- ![Cablaggio](img/cablaggio.jpg) -->
