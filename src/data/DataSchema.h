#ifndef VUESP_DATA_SCHEMA_H
#define VUESP_DATA_SCHEMA_H

#include "../const/protocol.h"
#include "./DataField.h"

// Structs exposed to scripts. This is the only manual list: field types,
// offsets and sizes are taken from the struct definitions above.

static const DataField kDeviceFields[] = {
    DATA_FIELD(Device, analog, DATA_RW),
    DATA_FIELD(Device, now, DATA_R),
    DATA_FIELD(Device, list, DATA_RW),
    DATA_FIELD(Device, message, DATA_RW),
};

static const uint8_t kDeviceFieldCount =
    (uint8_t)(sizeof(kDeviceFields) / sizeof(kDeviceFields[0]));

static const DataField kInfoFields[] = {
    DATA_FIELD(Info, firmware, DATA_R),
    DATA_FIELD(Info, totalBytes, DATA_R),
    DATA_FIELD(Info, usedBytes, DATA_R),
    DATA_FIELD(Info, id, DATA_R),
    DATA_FIELD(Info, uptime, DATA_R),
    DATA_FIELD(Info, date, DATA_RW),
    DATA_FIELD(Info, name, DATA_R),
    DATA_FIELD(Info, board, DATA_R),
    DATA_FIELD(Info, freeHeap, DATA_R),
    DATA_FIELD(Info, minFreeHeap, DATA_R),
    DATA_FIELD(Info, maxBlock, DATA_R),
    DATA_FIELD(Info, stackFree, DATA_R),
    DATA_FIELD(Info, loopLastUs, DATA_R),
    DATA_FIELD(Info, loopMaxUs, DATA_R),
    DATA_FIELD(Info, loopP95Us, DATA_R),
    DATA_FIELD(Info, loopCount, DATA_R),
    DATA_FIELD(Info, fragmentation, DATA_R),
    DATA_FIELD(Info, clients, DATA_R),
    DATA_FIELD(Info, scripts, DATA_R),
    DATA_FIELD(Info, peers, DATA_R),
    DATA_FIELD(Info, wifi, DATA_R),
    DATA_FIELD(Info, diagnostics, DATA_R),
};

static const uint8_t kInfoFieldCount =
    (uint8_t)(sizeof(kInfoFields) / sizeof(kInfoFields[0]));

static const DataStructSchema kDataSchemas[] = {
    {"device", "Device", kDeviceFields, kDeviceFieldCount},
    {"info", "Info", kInfoFields, kInfoFieldCount},
};

static const uint8_t kDataSchemaCount =
    (uint8_t)(sizeof(kDataSchemas) / sizeof(kDataSchemas[0]));

#endif
