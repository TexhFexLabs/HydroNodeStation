#include "solar.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    solar_acc_t acc;
    solar_block_t b;
    Solar_Reset(&acc);
    Solar_Block(&acc, &b);
    /* Nothing measured: every field is missing. */
    assert(b.v_mv == 0xFFFF && b.i_01ma == 0xFFFF && b.p_mw == 0xFFFF &&
           b.e_01mwh == 0xFFFF && b.sun_ratio == 0xFFFF && b.adc_mv == 0xFFFF);
    /* 45 samples at 5000 mV / 200.0 mA = 1 W for 6 min (45 * 8 s): 100 mWh, all sunny. */
    for (int i = 0; i < 45; i++)
        Solar_Add(&acc, &(solar_sample_t){ true, 5000U, 2000U, true, 5100U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.v_mv == 5000U && b.i_01ma == 2000U && b.p_mw == 1000U);
    assert(b.e_01mwh == 1000U && b.sun_ratio == 10000U && b.adc_mv == 5100U);
    /* Diffuse clouds under load: 5.0 V / 10.0 mA = 50 mW (< 68 mW P_SUN), ADC 5.6 V (> V_SUN).
     * Under load, only power decides: no sunshine! */
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ true, 5000U, 100U, true, 5600U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.sun_ratio == 0U && b.p_mw == 50U);
    /* Shade: 4.2 V / 1.0 mA = 4.2 mW (< 68 mW P_SUN); ADC 4.3 V (< 5.5 V V_SUN). */
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ true, 4200U, 10U, true, 4300U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.sun_ratio == 0U && b.p_mw == 4U && b.e_01mwh == 0U);
    /* Diffuse clouds in idle (full battery): 0 mA, ADC 5400 mV <= 5500 mV V_SUN: no sunshine! */
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ true, 5300U, 0U, true, 5400U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.sun_ratio == 0U && b.p_mw == 0U);
    /* Full sun in idle (full battery): 0 mA, ADC 5800 mV > 5500 mV V_SUN: sunshine! */
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ true, 5700U, 0U, true, 5800U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.sun_ratio == 10000U && b.p_mw == 0U);
    /* INA226 missing: its fields are missing, ADC decides via V_SUN. */
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ false, 0U, 0U, true, 5400U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.v_mv == 0xFFFF && b.i_01ma == 0xFFFF && b.p_mw == 0xFFFF && b.e_01mwh == 0xFFFF);
    assert(b.adc_mv == 5400U && b.sun_ratio == 0U);
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ false, 0U, 0U, true, 5800U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.adc_mv == 5800U && b.sun_ratio == 10000U);
    /* Long gap without an accepted block: sums saturate below the sentinel. */
    Solar_Reset(&acc);
    for (int i = 0; i < 3000; i++)
        Solar_Add(&acc, &(solar_sample_t){ true, 6900U, 12000U, true, 6900U, false, 0 });
    Solar_Block(&acc, &b);
    assert(b.e_01mwh == 0xFFFE && b.sun_ratio == 10000U && b.p_mw == 8280U && b.v_mv == 6900U);
    /* Charge rate: no sample is missing, the mean rounds half away from zero. */
    assert(b.crate_x100 == SOLAR_CRATE_MISSING);
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ .crate_valid = true, .crate_x100 = 20 });
    Solar_Add(&acc, &(solar_sample_t){ .crate_valid = true, .crate_x100 = 41 });
    Solar_Add(&acc, &(solar_sample_t){ .crate_valid = false, .crate_x100 = 32767 });
    Solar_Block(&acc, &b);
    assert(b.crate_x100 == 31);
    Solar_Reset(&acc);
    Solar_Add(&acc, &(solar_sample_t){ .crate_valid = true, .crate_x100 = -20 });
    Solar_Add(&acc, &(solar_sample_t){ .crate_valid = true, .crate_x100 = -41 });
    Solar_Block(&acc, &b);
    assert(b.crate_x100 == -31);
    Solar_Reset(&acc);
    for (int i = 0; i < 3000; i++)
        Solar_Add(&acc, &(solar_sample_t){ .crate_valid = true, .crate_x100 = -32767 });
    Solar_Block(&acc, &b);
    assert(b.crate_x100 == -32767);
    /* A block waits in the modem while samples keep coming: only what it
     * carried leaves the accumulator. */
    Solar_Reset(&acc);
    for (int i = 0; i < 10; i++) Solar_Add(&acc, &(solar_sample_t){ true, 5000U, 2000U, true, 5100U, true, 100 });
    solar_acc_t sent = acc;
    for (int i = 0; i < 3; i++) Solar_Add(&acc, &(solar_sample_t){ true, 4000U, 100U, false, 0U, true, -50 });
    Solar_Subtract(&acc, &sent);
    assert(acc.ina_n == 3U && acc.adc_n == 0U && acc.crate_n == 3U && acc.sun_n == 0U);
    Solar_Block(&acc, &b);
    assert(b.v_mv == 4000U && b.i_01ma == 100U && b.adc_mv == 0xFFFF && b.crate_x100 == -50);
    Solar_Subtract(&acc, &acc);
    Solar_Block(&acc, &b);
    assert(b.v_mv == 0xFFFF && b.crate_x100 == SOLAR_CRATE_MISSING);
    puts("Solar: means, V x I power, energy in 0.1 mWh, sun ratio, sentinels, saturation and mean charge rate passed");
    return 0;
}
