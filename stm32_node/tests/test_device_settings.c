#include "device_settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Bytes from tests/vectors/station-settings-vectors.json, the file the backend
 * parser (hydronode-backend, StationSettingsReportTest) reads as well.
 * Layout 2 (firmware 2.2.1): 20 bytes, charge tiers in bytes 18 and 19. */
static const uint8_t REPORT_FACTORY[] = {0x02,0x02,0x02,0x02,0x00,0x00,0x01,0x2C,0x0D,0xAC,0x0C,0xE4,0x0C,0x80,0x0E,0x10,0x00,0x01,0x19,0x0A};
static const uint8_t REPORT_REV7_SAVE[] = {0x02,0x02,0x02,0x02,0x07,0x01,0x02,0x58,0x0D,0x7A,0x0C,0xB2,0x0C,0x1C,0x0D,0xDE,0x00,0x03,0x1E,0x0F};
static const uint8_t REPORT_REV8_MINIMAL[] = {0x02,0x02,0x02,0x02,0x08,0x04,0x00,0xB4,0x0D,0xAC,0x0C,0xE4,0x0C,0x80,0x0D,0xDE,0x00,0x03,0x19,0x0A};
static const uint8_t REPORT_REV255_RECOVERY[] = {0x02,0x02,0x02,0x02,0xFF,0x02,0x0E,0x10,0x0D,0xAC,0x0C,0xE4,0x0C,0x80,0x0E,0x10,0x00,0x07,0x00,0x00};
/* 12 bytes from a backend before 2.2.1: the tiers stay as they are. */
static const uint8_t DOWNLINK_REV7[] = {0x14,0x07,0x02,0x58,0x0D,0x7A,0x0C,0xB2,0x0C,0x1C,0x0D,0xDE};
static const uint8_t DOWNLINK_REV1[] = {0x14,0x01,0x01,0x2C,0x0D,0xAC,0x0C,0xE4,0x0C,0x80,0x0E,0x10};
/* 14 bytes: revision 7, 600 s, 3.45/3.25/3.10/3.55 V, save 30 %, minimal 15 %. */
static const uint8_t DOWNLINK14_REV7[] = {0x14,0x07,0x02,0x58,0x0D,0x7A,0x0C,0xB2,0x0C,0x1C,0x0D,0xDE,0x1E,0x0F};
/* 14 bytes: revision 9, station defaults, both tiers off. */
static const uint8_t DOWNLINK14_REV9_OFF[] = {0x14,0x09,0x00,0xB4,0x0D,0xAC,0x0C,0xE4,0x0C,0x80,0x0E,0x10,0x00,0x00};

static int same(const device_settings_t *a, const device_settings_t *b)
{
    return a->revision == b->revision && a->interval_s == b->interval_s && a->th.save == b->th.save &&
           a->th.recovery == b->th.recovery && a->th.standby == b->th.standby && a->th.resume == b->th.resume &&
           a->soc.save == b->soc.save && a->soc.minimal == b->soc.minimal;
}

static settings_report_info_t info(power_mode_t mode, uint16_t flags)
{
    return (settings_report_info_t){.fw_major = 2, .fw_minor = 2, .hardware = 2, .mode = mode, .flags = flags};
}

int main(void)
{
    device_settings_t s, d;
    uint8_t out[SETTINGS_REPORT_LEN];
    assert(sizeof out == 20U);

    /* Report bytes are the backend vectors. */
    DeviceSettings_Defaults(&s, 300);
    assert(s.soc.save == 25U && s.soc.minimal == 10U);
    settings_report_info_t i = info(POWER_NORMAL, SETTINGS_FLAG_IWDG_STDBY);
    DeviceSettings_BuildReport(&s, &i, out);
    assert(memcmp(out, REPORT_FACTORY, sizeof out) == 0);
    d = s;
    assert(DeviceSettings_ParseDownlink(DOWNLINK14_REV7, sizeof DOWNLINK14_REV7, &d));
    assert(d.revision == 7 && d.interval_s == 600 && d.th.save == 3450 && d.th.recovery == 3250);
    assert(d.th.standby == 3100 && d.th.resume == 3550 && d.soc.save == 30U && d.soc.minimal == 15U);
    i = info(POWER_SAVE, SETTINGS_FLAG_IWDG_STDBY | SETTINGS_FLAG_FROM_NVM);
    DeviceSettings_BuildReport(&d, &i, out);
    assert(memcmp(out, REPORT_REV7_SAVE, sizeof out) == 0);
    /* MINIMAL is mode byte 4: 3 is Standby on the backend side. */
    device_settings_t m = s;
    m.revision = 8; m.interval_s = 180; m.th.resume = 3550;
    i = info(POWER_MINIMAL, SETTINGS_FLAG_IWDG_STDBY | SETTINGS_FLAG_FROM_NVM);
    DeviceSettings_BuildReport(&m, &i, out);
    assert(out[5] == 4U && memcmp(out, REPORT_REV8_MINIMAL, sizeof out) == 0);
    s.revision = 255; s.interval_s = 3600; s.soc = (power_soc_t){0, 0};
    i = info(POWER_RECOVERY, SETTINGS_FLAG_IWDG_STDBY | SETTINGS_FLAG_FROM_NVM | SETTINGS_FLAG_PULSE);
    DeviceSettings_BuildReport(&s, &i, out);
    assert(memcmp(out, REPORT_REV255_RECOVERY, sizeof out) == 0);

    /* 12-byte command keeps the tiers the station runs, 14 bytes set them. */
    DeviceSettings_Defaults(&d, 180);
    d.soc = (power_soc_t){40, 20};
    assert(DeviceSettings_ParseDownlink(DOWNLINK_REV1, sizeof DOWNLINK_REV1, &d));
    assert(d.revision == 1 && d.interval_s == 300 && d.th.resume == 3600);
    assert(d.soc.save == 40U && d.soc.minimal == 20U);
    assert(DeviceSettings_ParseDownlink(DOWNLINK_REV7, sizeof DOWNLINK_REV7, &d));
    assert(d.revision == 7 && d.soc.save == 40U && d.soc.minimal == 20U);
    assert(DeviceSettings_ParseDownlink(DOWNLINK14_REV9_OFF, sizeof DOWNLINK14_REV9_OFF, &d));
    assert(d.revision == 9 && d.interval_s == 180 && d.soc.save == 0U && d.soc.minimal == 0U);

    /* Refused downlinks leave the target untouched. */
    uint8_t bad[SETTINGS_DOWNLINK_LEN];
    memcpy(bad, DOWNLINK14_REV7, sizeof bad);
    DeviceSettings_Defaults(&s, 180);
    d = s;
    assert(!DeviceSettings_ParseDownlink(bad, 13U, &d));                     /* 13 bytes */
    assert(!DeviceSettings_ParseDownlink(bad, 11U, &d));                     /* 11 bytes */
    assert(!DeviceSettings_ParseDownlink(bad, 0, &d));
    assert(!DeviceSettings_ParseDownlink(NULL, sizeof bad, &d));
    bad[1] = 0;  assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d));  /* revision 0 */
    bad[1] = 7; bad[2] = 0; bad[3] = 29;                                       /* 29 s */
    assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d));
    bad[2] = 0x0E; bad[3] = 0x11;                                              /* 3601 s */
    assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d));
    bad[2] = 0x02; bad[3] = 0x58; bad[9] = 0x6A;                               /* standby 3178 ok */
    assert(DeviceSettings_ParseDownlink(bad, sizeof bad, &d));
    d = s;
    bad[8] = 0x0C; bad[9] = 0x9F;                                              /* standby 3231, recovery 3250 */
    assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d));
    bad[8] = 0x0C; bad[9] = 0x1C;
    bad[12] = 4;  assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d)); /* save 4 % */
    bad[12] = 81; assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d)); /* save 81 % */
    bad[12] = 19; bad[13] = 15;
    assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d));               /* minimal + 5 > save */
    bad[12] = 20; assert(DeviceSettings_ParseDownlink(bad, sizeof bad, &d));  /* smallest gap */
    d = s;
    bad[12] = 0; bad[13] = 80; assert(DeviceSettings_ParseDownlink(bad, sizeof bad, &d)); /* save off */
    d = s;
    bad[12] = 80; bad[13] = 0; assert(DeviceSettings_ParseDownlink(bad, sizeof bad, &d)); /* minimal off */
    d = s;
    bad[12] = 30; bad[13] = 3; assert(!DeviceSettings_ParseDownlink(bad, sizeof bad, &d)); /* minimal 3 % */
    assert(same(&d, &s));

    /* NVM record: round trip, erased, CRC, version, rules. */
    uint8_t rec[SETTINGS_RECORD_LEN];
    d = s;
    assert(DeviceSettings_ParseDownlink(DOWNLINK14_REV7, sizeof DOWNLINK14_REV7, &d));
    DeviceSettings_EncodeRecord(&d, rec);
    assert(rec[0] == 2U && rec[12] == 30U && rec[13] == 15U);
    device_settings_t loaded;
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_LOADED);
    assert(same(&loaded, &d));
    memset(rec, 0xFF, sizeof rec);
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_EMPTY);
    DeviceSettings_EncodeRecord(&d, rec);
    rec[5] ^= 0x01;
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_CORRUPT);
    DeviceSettings_EncodeRecord(&d, rec);
    rec[0] = 3;
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_CORRUPT);
    device_settings_t broken = d;
    broken.th.standby = broken.th.recovery;                                   /* valid CRC, broken rule */
    DeviceSettings_EncodeRecord(&broken, rec);
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_CORRUPT);
    broken = d;
    broken.soc = (power_soc_t){10, 10};                                       /* valid CRC, broken tiers */
    DeviceSettings_EncodeRecord(&broken, rec);
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_CORRUPT);
    assert(same(&loaded, &d));                                                 /* untouched on failure */
    /* A version 1 record (firmware 2.1 to 2.2.0, zeros in 12 and 13) loads
     * its values with the default tiers. CRC-16/CCITT-FALSE over bytes 0..13. */
    static const uint8_t REC_V1_REV7[SETTINGS_RECORD_LEN] =
        {0x01,0x07,0x02,0x58,0x0D,0x7A,0x0C,0xB2,0x0C,0x1C,0x0D,0xDE,0x00,0x00,0x00,0x00};
    uint8_t v1[SETTINGS_RECORD_LEN];
    memcpy(v1, REC_V1_REV7, sizeof v1);
    {
        uint16_t crc = 0xFFFFU;
        for (unsigned k = 0; k < 14U; ++k)
        {
            crc ^= (uint16_t)(v1[k] << 8);
            for (unsigned bit = 0; bit < 8U; ++bit)
                crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
        v1[14] = (uint8_t)(crc >> 8); v1[15] = (uint8_t)crc;
    }
    assert(DeviceSettings_DecodeRecord(v1, &loaded) == SETTINGS_LOADED);
    assert(loaded.revision == 7 && loaded.th.resume == 3550 && loaded.soc.save == 25U && loaded.soc.minimal == 10U);
    /* Factory record: version 2, revision 0, interval, default tiers. */
    DeviceSettings_Defaults(&s, 180);
    DeviceSettings_EncodeRecord(&s, rec);
    assert(rec[0] == 2 && rec[1] == 0 && rec[2] == 0x00 && rec[3] == 0xB4 && rec[12] == 25 && rec[13] == 10);
    assert(DeviceSettings_DecodeRecord(rec, &loaded) == SETTINGS_LOADED && loaded.interval_s == 180);

    assert(DeviceSettings_IntervalValid(30) && DeviceSettings_IntervalValid(3600));
    assert(!DeviceSettings_IntervalValid(29) && !DeviceSettings_IntervalValid(3601));
    puts("Device settings: layout 2 report = backend vectors, MINIMAL mode byte 4, downlink 0x14 in 12 and 14 bytes, charge tier rules, NVM record v2 and v1 upgrade passed");
    return 0;
}
