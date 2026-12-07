// Host-side generator input for the script data schema. Includes the same
// C++ table the firmware uses and prints it as JSON. No Arduino dependencies.

#include "../../src/data/DataSchema.h"

#include <stdio.h>

static void printString(const char* value) {
  putchar('"');
  if (value) {
    for (const char* p = value; *p; p++) {
      if (*p == '"' || *p == '\\') putchar('\\');
      putchar(*p);
    }
  }
  putchar('"');
}

static const char* kindName(uint8_t kind) {
  switch (kind) {
    case DATA_KIND_UINT:
      return "uint";
    case DATA_KIND_INT:
      return "int";
    case DATA_KIND_FLOAT:
      return "float";
    case DATA_KIND_STRING:
      return "string";
    case DATA_KIND_BYTES:
      return "bytes";
    default:
      return "unknown";
  }
}

int main() {
  printf("{\"structs\":[");
  for (uint8_t i = 0; i < kDataSchemaCount; i++) {
    const DataStructSchema& schema = kDataSchemas[i];
    if (i) putchar(',');
    printf("{\"name\":");
    printString(schema.name);
    printf(",\"type\":");
    printString(schema.type);
    printf(",\"fields\":[");
    for (uint8_t j = 0; j < schema.count; j++) {
      const DataField& field = schema.fields[j];
      if (j) putchar(',');
      printf("{\"name\":");
      printString(field.name);
      printf(",\"kind\":");
      printString(kindName(field.kind));
      printf(",\"size\":%u,\"writable\":%s}", (unsigned)field.size,
             field.access == DATA_RW ? "true" : "false");
    }
    printf("]}");
  }
  printf("]}\n");
  return 0;
}
