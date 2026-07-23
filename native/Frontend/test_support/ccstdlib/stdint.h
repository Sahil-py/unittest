/* Minimal stub of the TASKING toolchain <stdint.h>, for the SAS_ECU parse regression.
   The real header ships with the compiler and is not part of the corpus; without the base
   fixed-width typedefs, every `typedef intN_t Foo;` in the project cascades into a parse
   failure. This mirrors the toolchain header the production build assumes on its -I path.
   TASKING TriCore ABI widths (data_types.json): int 32-bit, long 32-bit, long long 64-bit. */
#ifndef _CDI_STUB_STDINT_H
#define _CDI_STUB_STDINT_H

typedef signed char        int8_t;
typedef unsigned char      uint8_t;
typedef short              int16_t;
typedef unsigned short     uint16_t;
typedef int                int32_t;
typedef unsigned int       uint32_t;
typedef long long          int64_t;
typedef unsigned long long uint64_t;

typedef signed char        int_least8_t;
typedef unsigned char      uint_least8_t;
typedef short              int_least16_t;
typedef unsigned short     uint_least16_t;
typedef int                int_least32_t;
typedef unsigned int       uint_least32_t;
typedef long long          int_least64_t;
typedef unsigned long long uint_least64_t;

typedef int                int_fast8_t;
typedef unsigned int       uint_fast8_t;
typedef int                int_fast16_t;
typedef unsigned int       uint_fast16_t;
typedef int                int_fast32_t;
typedef unsigned int       uint_fast32_t;
typedef long long          int_fast64_t;
typedef unsigned long long uint_fast64_t;

typedef long long          intmax_t;
typedef unsigned long long uintmax_t;
typedef int                intptr_t;    /* pointers are 32-bit on TriCore */
typedef unsigned int       uintptr_t;

#endif
