#ifndef VUESP_DATA_FIELD_H
#define VUESP_DATA_FIELD_H

#include <stddef.h>
#include <stdint.h>

// Host-compatible description of one field exposed to the script engine.
// The table is generated from real struct fields with offsetof/decltype/sizeof,
// so the struct definition stays the single source of truth.

enum DataFieldKind : uint8_t {
  DATA_KIND_UINT = 0,
  DATA_KIND_INT,
  DATA_KIND_FLOAT,
  DATA_KIND_STRING,
  DATA_KIND_BYTES
};

enum DataAccess : uint8_t {
  DATA_R = 0,
  DATA_RW = 1
};

struct DataField {
  const char* name;
  uint16_t offset;
  uint8_t kind;
  uint8_t size;
  uint8_t access;
};

struct DataStructSchema {
  const char* name;
  const char* type;
  const DataField* fields;
  uint8_t count;
};

// Maps a C++ field type to the script data kind. Unknown types intentionally
// fail to compile: a field must be classified before it can be exposed.
template <typename T>
struct DataKindOf;

template <>
struct DataKindOf<uint8_t> {
  enum { value = DATA_KIND_UINT };
};

template <>
struct DataKindOf<bool> {
  enum { value = DATA_KIND_UINT };
};

template <>
struct DataKindOf<uint16_t> {
  enum { value = DATA_KIND_UINT };
};

template <>
struct DataKindOf<uint32_t> {
  enum { value = DATA_KIND_UINT };
};

template <>
struct DataKindOf<uint64_t> {
  enum { value = DATA_KIND_UINT };
};

template <>
struct DataKindOf<int8_t> {
  enum { value = DATA_KIND_INT };
};

template <>
struct DataKindOf<int16_t> {
  enum { value = DATA_KIND_INT };
};

template <>
struct DataKindOf<int32_t> {
  enum { value = DATA_KIND_INT };
};

template <>
struct DataKindOf<int64_t> {
  enum { value = DATA_KIND_INT };
};

template <>
struct DataKindOf<float> {
  enum { value = DATA_KIND_FLOAT };
};

template <>
struct DataKindOf<double> {
  enum { value = DATA_KIND_FLOAT };
};

template <size_t N>
struct DataKindOf<char[N]> {
  enum { value = DATA_KIND_STRING };
};

template <size_t N>
struct DataKindOf<uint8_t[N]> {
  enum { value = DATA_KIND_BYTES };
};

#define DATA_FIELD(Type, name, access)                                         \
  {                                                                            \
    #name, (uint16_t)offsetof(Type, name),                                     \
        (uint8_t)DataKindOf<decltype(Type::name)>::value,                      \
        (uint8_t)sizeof(Type::name), (uint8_t)(access)                         \
  }

#endif
