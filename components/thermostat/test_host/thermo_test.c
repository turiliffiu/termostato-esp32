/* Test su PC della logica del termostato (nessun hardware). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "thermostat.h"

#define S(x) ((int64_t)(x) * 1000)

int main(void)
{
    thermostat_t t;
    thermo_init(&t, 0);

    /* COMFORT 21 +/- 0.5: acceso sotto 20.5, spento sopra 21.5, nella banda mantiene */
    assert(thermo_step(&t, true, 20.6f, S(1)) == false);
    assert(thermo_step(&t, true, 20.4f, S(2)) == true);
    assert(thermo_step(&t, true, 21.4f, S(3)) == true);
    assert(thermo_step(&t, true, 21.6f, S(4)) == false);
    assert(thermo_step(&t, true, 20.6f, S(5)) == false);

    /* ECO 18 */
    t.cfg.mode = THERMO_MODE_ECO;
    assert(thermo_target(&t) == 18.0f);
    assert(thermo_step(&t, true, 19.0f, S(6)) == false);
    assert(thermo_step(&t, true, 17.4f, S(7)) == true);

    /* MANUALE */
    t.cfg.mode = THERMO_MODE_MANUAL;
    t.cfg.manual_c = 24.0f;
    assert(thermo_target(&t) == 24.0f);

    /* sistema spento: relè sempre OFF */
    t.cfg.enabled = false;
    assert(thermo_step(&t, true, 10.0f, S(8)) == false);

    /* sensore: mantiene lo stato fino al timeout (300 s), poi OFF con guasto */
    thermo_init(&t, S(1000));
    assert(thermo_step(&t, true, 20.0f, S(1001)) == true);
    assert(thermo_step(&t, false, 0.0f, S(1100)) == true);
    assert(t.sensor_fault == false);
    assert(thermo_step(&t, false, 0.0f, S(1301)) == false);
    assert(t.sensor_fault == true);
    assert(thermo_step(&t, true, NAN, S(1310)) == false);
    assert(t.sensor_fault == true);

    /* ripresa: una lettura valida cancella il guasto e riprende la regolazione */
    assert(thermo_step(&t, true, 20.0f, S(1400)) == true);
    assert(t.sensor_fault == false);

    /* valori fuori range riportati ai predefiniti */
    thermo_config_t c;
    thermo_config_defaults(&c);
    c.comfort_c = 40.0f;
    c.eco_c = 5.0f;
    c.mode = (thermo_mode_t)9;
    assert(thermo_config_sanitize(&c) == true);
    assert(c.comfort_c == 21.0f && c.eco_c == 18.0f && c.mode == THERMO_MODE_COMFORT);
    assert(thermo_config_sanitize(&c) == false);

    printf("thermostat: tutti i test OK\n");
    return 0;
}
