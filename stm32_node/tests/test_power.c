#include "power_policy.h"
#include <assert.h>
#include <stdio.h>
static const power_thresholds_t DEF = POWER_DEFAULT_THRESHOLDS;

int main(void)
{
    power_policy_t p;
    PowerPolicy_Init(&p,&DEF,4200,true); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3490,true,9); assert(p.mode==POWER_NORMAL);      /* one reading is no trend */
    PowerPolicy_Update(&p,3490,true,10); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3550,true,20); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3650,true,30); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3290,true,39); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3290,true,40); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3700,true,50); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3590,true,100); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3700,true,110);
    PowerPolicy_Update(&p,3700,true,169); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3700,true,170); assert(p.mode==POWER_NORMAL);
    /* Invalid readings (2.2.2): never RECOVERY. A 20-second bus disturbance
     * (readings at T-16.5, T-12, T-6, T) changes nothing; three or more over
     * 3 minutes mean "voltage unknown": SAVE plan, still on air. */
    for(int i=0;i<4;i++) { PowerPolicy_Update(&p,65535,false,180+6*i); assert(p.mode==POWER_NORMAL && !p.unknown); }
    PowerPolicy_Update(&p,3700,true,240); assert(p.mode==POWER_NORMAL && p.failures==0);
    for(int i=0;i<3;i++) { PowerPolicy_Update(&p,65535,false,300+60*i); assert(p.mode==POWER_NORMAL && !p.unknown); }
    PowerPolicy_Update(&p,65535,false,480); assert(p.mode==POWER_SAVE && p.unknown);       /* 4 readings, 180 s */
    for(uint32_t t=540;t<5*86400;t+=60) PowerPolicy_Update(&p,65535,false,t);
    assert(p.mode==POWER_SAVE && p.unknown && !p.standby);                                 /* days dead: no RECOVERY */
    PowerPolicy_Update(&p,3600,true,5*86400); assert(p.mode==POWER_SAVE && !p.unknown);    /* SAVE exit hysteresis */
    PowerPolicy_Update(&p,3650,true,5*86400+60); assert(p.mode==POWER_NORMAL);
    /* Unknown, then a real low voltage: RECOVERY needs the two valid readings. */
    for(int i=0;i<5;i++) PowerPolicy_Update(&p,65535,false,6*86400+60*i);
    assert(p.unknown);
    PowerPolicy_Update(&p,3250,true,6*86400+400); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3250,true,6*86400+460); assert(p.mode==POWER_RECOVERY);
    /* In RECOVERY invalid readings keep it there and break the stable row. */
    PowerPolicy_Update(&p,3700,true,6*86400+500);
    for(int i=0;i<5;i++) { PowerPolicy_Update(&p,65535,false,6*86400+520+60*i); assert(p.mode==POWER_RECOVERY && !p.unknown); }
    PowerPolicy_Update(&p,3700,true,6*86400+900); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3700,true,6*86400+960); assert(p.mode==POWER_NORMAL);
    /* Seconds wrap inside a row of invalid readings. */
    PowerPolicy_Update(&p,65535,false,UINT32_MAX-100);
    PowerPolicy_Update(&p,65535,false,UINT32_MAX-10);
    PowerPolicy_Update(&p,65535,false,40); assert(!p.unknown);
    PowerPolicy_Update(&p,65535,false,90); assert(p.unknown && p.mode==POWER_SAVE);
    PowerPolicy_Init(&p,&DEF,65535,false); assert(p.mode==POWER_RECOVERY);
    PowerPolicy_Update(&p,3700,true,UINT32_MAX-30);
    PowerPolicy_Update(&p,3700,true,30); assert(p.mode==POWER_NORMAL);
    /* Standby: two valid readings below 3200 mV in a row, invalid ones never. */
    PowerPolicy_Init(&p,&DEF,3700,true);
    PowerPolicy_Update(&p,3190,true,0); assert(p.mode==POWER_NORMAL && !p.standby);
    PowerPolicy_Update(&p,3290,true,1); assert(p.mode==POWER_RECOVERY && !p.standby);
    PowerPolicy_Update(&p,65535,false,2); assert(!p.standby);
    PowerPolicy_Update(&p,3190,true,3); assert(!p.standby);
    PowerPolicy_Update(&p,3210,true,4); assert(!p.standby);
    PowerPolicy_Update(&p,3180,true,5); assert(!p.standby);
    PowerPolicy_Update(&p,3170,true,6); assert(p.standby && p.mode==POWER_RECOVERY);
    for(int i=0;i<5;i++) PowerPolicy_Update(&p,65535,false,7+i);
    assert(!p.standby);
    PowerPolicy_Update(&p,3300,true,20); PowerPolicy_Update(&p,3300,true,21); assert(!p.standby);
    /* Field case (2026-12-10): rest 3724 mV, one reading 3488 mV under the
     * SPS30 fan. Neither SAVE nor RECOVERY from single dips, also not from
     * dips that alternate with good readings or are cut by a missing one. */
    PowerPolicy_Init(&p,&DEF,3724,true);
    for(uint32_t t=0;t<20;t+=2){
        PowerPolicy_Update(&p,3488,true,t); assert(p.mode==POWER_NORMAL);
        PowerPolicy_Update(&p,3724,true,t+1); assert(p.mode==POWER_NORMAL);
    }
    PowerPolicy_Update(&p,3250,true,30); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,65535,false,31); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3250,true,32); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3250,true,33); assert(p.mode==POWER_RECOVERY);
    /* A dip in SAVE never ends SAVE early or starts RECOVERY by itself. */
    PowerPolicy_Init(&p,&DEF,3700,true);
    PowerPolicy_Update(&p,3480,true,1); PowerPolicy_Update(&p,3480,true,2); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3200,true,3); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3480,true,4); assert(p.mode==POWER_SAVE);
    /* Charge tiers (2.2.1): defaults save 25 %, minimal 10 %, two gauge
     * readings in a row, out at level + 5, stricter of voltage and charge. */
    PowerPolicy_Init(&p,&DEF,3800,true);
    assert(p.soc.save==25U && p.soc.minimal==10U && p.tier==POWER_TIER_NONE);
    PowerPolicy_GaugeReading(&p,2500); PowerPolicy_Update(&p,3800,true,1); assert(p.mode==POWER_NORMAL);
    PowerPolicy_GaugeReading(&p,2490); PowerPolicy_Update(&p,3800,true,2); assert(p.mode==POWER_SAVE);
    PowerPolicy_GaugeReading(&p,2990); PowerPolicy_Update(&p,3800,true,3); assert(p.mode==POWER_SAVE);
    PowerPolicy_GaugeReading(&p,1000); PowerPolicy_Update(&p,3720,true,4); assert(p.mode==POWER_SAVE);
    PowerPolicy_GaugeReading(&p,900);  PowerPolicy_Update(&p,3720,true,5); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_GaugeReading(&p,1499); PowerPolicy_Update(&p,3720,true,6); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_GaugeReading(&p,1500); PowerPolicy_Update(&p,3720,true,7); assert(p.mode==POWER_SAVE);   /* steps down */
    PowerPolicy_GaugeReading(&p,3000); PowerPolicy_Update(&p,3720,true,8); assert(p.mode==POWER_NORMAL);
    /* A charge dip of one reading changes nothing. */
    PowerPolicy_GaugeReading(&p,800);  PowerPolicy_Update(&p,3720,true,9); assert(p.mode==POWER_NORMAL);
    PowerPolicy_GaugeReading(&p,3000); PowerPolicy_Update(&p,3720,true,10); assert(p.mode==POWER_NORMAL);
    /* Voltage still decides alone: SAVE from the voltage while the charge is fine. */
    PowerPolicy_Update(&p,3450,true,11); PowerPolicy_Update(&p,3450,true,12); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3650,true,13); assert(p.mode==POWER_NORMAL);
    /* MINIMAL beats a voltage SAVE, RECOVERY beats everything. */
    PowerPolicy_GaugeReading(&p,500); PowerPolicy_GaugeReading(&p,500);
    PowerPolicy_Update(&p,3450,true,14); PowerPolicy_Update(&p,3450,true,15); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_Update(&p,3250,true,16); PowerPolicy_Update(&p,3250,true,17); assert(p.mode==POWER_RECOVERY);
    /* Back from RECOVERY: the charge tier still holds. */
    PowerPolicy_Update(&p,3700,true,20); PowerPolicy_Update(&p,3700,true,80); assert(p.mode==POWER_MINIMAL);
    /* A dead gauge: the tier holds for two readings, then the voltage decides. */
    PowerPolicy_GaugeReading(&p,POWER_SOC_UNKNOWN); PowerPolicy_Update(&p,3700,true,81); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_GaugeReading(&p,POWER_SOC_UNKNOWN); PowerPolicy_Update(&p,3700,true,82); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_GaugeReading(&p,POWER_SOC_UNKNOWN); PowerPolicy_Update(&p,3700,true,83); assert(p.mode==POWER_NORMAL);
    /* Tiers off: only the voltage. Only minimal on: no SAVE from the charge. */
    PowerPolicy_Init(&p,&DEF,3800,true);
    PowerPolicy_SetSoc(&p,&(power_soc_t){0,0});
    PowerPolicy_GaugeReading(&p,100); PowerPolicy_GaugeReading(&p,100);
    PowerPolicy_Update(&p,3800,true,1); assert(p.mode==POWER_NORMAL);
    PowerPolicy_SetSoc(&p,&(power_soc_t){0,10});
    PowerPolicy_GaugeReading(&p,2000); PowerPolicy_GaugeReading(&p,2000);
    PowerPolicy_Update(&p,3800,true,2); assert(p.mode==POWER_NORMAL);
    PowerPolicy_GaugeReading(&p,1000); PowerPolicy_GaugeReading(&p,1000);
    PowerPolicy_Update(&p,3800,true,3); assert(p.mode==POWER_MINIMAL);
    PowerPolicy_GaugeReading(&p,1500); PowerPolicy_Update(&p,3800,true,4); assert(p.mode==POWER_NORMAL);
    /* Charge tier rules. */
    assert(PowerPolicy_ValidateSoc(&(power_soc_t){25,10}) && PowerPolicy_ValidateSoc(&(power_soc_t){0,0}));
    assert(PowerPolicy_ValidateSoc(&(power_soc_t){15,10}) && !PowerPolicy_ValidateSoc(&(power_soc_t){14,10}));
    assert(PowerPolicy_ValidateSoc(&(power_soc_t){80,0}) && !PowerPolicy_ValidateSoc(&(power_soc_t){81,0}));
    assert(PowerPolicy_ValidateSoc(&(power_soc_t){0,5}) && !PowerPolicy_ValidateSoc(&(power_soc_t){0,4}));
    /* MINIMAL: no CO2/PM/UV, 15 min or the longer base interval. */
    for(uint8_t r=1;r<=POWER_ROUNDS;r++) assert(PowerPolicy_Measurements(POWER_MINIMAL,r)==0);
    assert(PowerPolicy_Interval(POWER_MINIMAL,180)==900 && PowerPolicy_Interval(POWER_MINIMAL,1800)==1800);
    assert(!PowerPolicy_MeasuresUv(POWER_MINIMAL) && PowerPolicy_MeasuresUv(POWER_SAVE) &&
           PowerPolicy_MeasuresUv(POWER_NORMAL) && !PowerPolicy_MeasuresUv(POWER_RECOVERY));
    assert(POWER_MINIMAL==4 && POWER_RECOVERY==2);
    puts("Power: charge tiers SAVE 25 %/MINIMAL 10 %, hysteresis, dips, voltage backstop, dead gauge, rules and MINIMAL plan passed");
    /* Measurement plan per mode over one 10-round cycle. */
    unsigned co2=0, pm=0;
    for(uint8_t r=1;r<=POWER_ROUNDS;r++){uint8_t m=PowerPolicy_Measurements(POWER_NORMAL,r);co2+=!!(m&POWER_MEASURE_CO2);pm+=!!(m&POWER_MEASURE_PM);}
    assert(co2==2 && pm==1);
    assert(PowerPolicy_Measurements(POWER_NORMAL,5)==POWER_MEASURE_CO2);
    assert(PowerPolicy_Measurements(POWER_NORMAL,10)==(POWER_MEASURE_CO2|POWER_MEASURE_PM));
    assert(PowerPolicy_Measurements(POWER_SAVE,5)==0 && PowerPolicy_Measurements(POWER_SAVE,10)==POWER_MEASURE_CO2);
    for(uint8_t r=0;r<=11;r++) assert(PowerPolicy_Measurements(POWER_RECOVERY,r)==0);
    assert(PowerPolicy_Measurements(POWER_NORMAL,0)==0 && PowerPolicy_Measurements(POWER_NORMAL,11)==0);
    /* 180 s / 360 s: CO2 every 15 min and PM every 30 min, SAVE CO2 hourly. */
    assert(PowerPolicy_Interval(POWER_NORMAL,180)==180 && PowerPolicy_Interval(POWER_SAVE,180)==360);
    /* Own thresholds (LiFePO4-like): every comparison follows them. */
    const power_thresholds_t own = {3100, 3000, 2800, 3200};
    assert(PowerPolicy_Validate(&own) && PowerPolicy_Validate(&DEF));
    PowerPolicy_Init(&p,&own,3150,true); assert(p.mode==POWER_RECOVERY);   /* boot needs Resume */
    PowerPolicy_Init(&p,&own,3200,true); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3099,true,0); PowerPolicy_Update(&p,3099,true,1); assert(p.mode==POWER_SAVE);
    PowerPolicy_Update(&p,3249,true,2); assert(p.mode==POWER_SAVE);        /* exit is Save + 150 */
    PowerPolicy_Update(&p,3250,true,3); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,2999,true,4); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,2999,true,4); assert(p.mode==POWER_RECOVERY && !p.standby);
    PowerPolicy_Update(&p,2799,true,5); PowerPolicy_Update(&p,2799,true,6); assert(p.standby);
    PowerPolicy_Update(&p,3200,true,10); PowerPolicy_Update(&p,3200,true,70);
    assert(p.mode==POWER_SAVE);                                            /* resumed below Save + 150 */
    /* New thresholds apply from the next reading. */
    PowerPolicy_Init(&p,&DEF,3700,true);
    PowerPolicy_SetThresholds(&p,&own); assert(p.mode==POWER_NORMAL);
    PowerPolicy_Update(&p,3400,true,1); PowerPolicy_Update(&p,3400,true,2); assert(p.mode==POWER_NORMAL);
    /* Rules of Power-Sync §5 on pack mV. */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){3500,3300,3251,3600}));  /* standby too close */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){3349,3300,3200,3600}));  /* recovery too close */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){3500,3300,3200,3399}));  /* resume too close */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){3500,3300,3200,3901}));  /* resume above save + 400 */
    assert(PowerPolicy_Validate(&(power_thresholds_t){3500,3300,3200,3900}));
    assert(PowerPolicy_Validate(&(power_thresholds_t){3350,3300,3250,3400}));   /* smallest gaps */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){3500,3300,2799,3600}));  /* below 2800 */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){4101,3300,3200,3800}));  /* above 4100 (backend LiPo) */
    assert(PowerPolicy_Validate(&(power_thresholds_t){4100,4000,3950,4100}));
    /* The lockout downlink of 2.2.1 (save 4200, recovery 4100, standby 4050, resume 4200) is refused. */
    assert(!PowerPolicy_Validate(&(power_thresholds_t){4200,4100,4050,4200}));
    /* Lockout count: seconds at or above the factory resume, tagged word,
     * cleared by a low reading, kept by an invalid one, saturating. */
    assert(PowerPolicy_LockoutSeconds(0U) == 0U && PowerPolicy_LockoutSeconds(12345U) == 0U);
    uint32_t w = 0U;
    for (int h = 0; h < 71; h++) w = PowerPolicy_LockoutAdd(w, 3900, true, 3600U);
    assert(PowerPolicy_LockoutSeconds(w) == 71U * 3600U && PowerPolicy_LockoutSeconds(w) < POWER_LOCKOUT_S);
    w = PowerPolicy_LockoutAdd(w, 65535, false, 3600U); assert(PowerPolicy_LockoutSeconds(w) == 71U * 3600U);
    w = PowerPolicy_LockoutAdd(w, POWER_DEFAULT_RESUME_MV, true, 3600U); assert(PowerPolicy_LockoutSeconds(w) >= POWER_LOCKOUT_S);
    w = PowerPolicy_LockoutAdd(w, POWER_DEFAULT_RESUME_MV - 1U, true, 3600U); assert(PowerPolicy_LockoutSeconds(w) == 0U);
    w = PowerPolicy_LockoutAdd(w, 3900, true, UINT32_MAX); w = PowerPolicy_LockoutAdd(w, 3900, true, 10U);
    assert(PowerPolicy_LockoutSeconds(w) == 0x00FFFFFFU);
    /* Old resume words above 4100 fall back to the default. */
    assert(PowerPolicy_UnpackResume(PowerPolicy_PackResume(4200))==POWER_DEFAULT_RESUME_MV);
    /* Resume through Standby: tagged backup word, default for anything else. */
    assert(PowerPolicy_UnpackResume(PowerPolicy_PackResume(3550))==3550);
    assert(PowerPolicy_UnpackResume(0U)==POWER_DEFAULT_RESUME_MV);
    assert(PowerPolicy_UnpackResume(3550U)==POWER_DEFAULT_RESUME_MV);
    assert(PowerPolicy_UnpackResume(PowerPolicy_PackResume(9000))==POWER_DEFAULT_RESUME_MV);
    puts("Power: own thresholds, save hysteresis at Save + 150, validation rules (4100 mV limit), lockout count and Standby resume word passed");
    puts("Power: two readings in a row before SAVE/RECOVERY, single load dips ignored passed");
    puts("Power: low voltage, missing readings never RECOVERY (unknown after 3 over 180 s = SAVE plan), hysteresis, restart stability, seconds wrap, adaptive measurement plan and standby entry passed");
}
