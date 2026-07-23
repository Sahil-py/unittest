/* beacon_types.h - shared vocabulary for the CDI "Beacon" corpus.
 *
 * Every kind of type the engine must model appears here once, deliberately: named/anonymous enums,
 * simple/nested/self-referential structs, plain and tagged unions, a bitfield record, and function
 * pointer typedefs (plain and as struct members). Counts are fixed in GROUND_TRUTH.md.
 */
#ifndef BEACON_TYPES_H
#define BEACON_TYPES_H

#include <stdint.h>
#include <stddef.h>

/* ---- fixed-width + boolean aliases (typedef of scalar) --------------------------------------- */
typedef uint8_t  bcn_u8;
typedef uint16_t bcn_u16;
typedef uint32_t bcn_u32;
typedef int32_t  bcn_i32;
typedef int32_t  bcn_fixed;    /* Q16.16 fixed-point (see fixed_point.h) */
typedef uint8_t  bcn_bool;     /* 0 / 1 */

#define BCN_TRUE  ((bcn_bool)1)
#define BCN_FALSE ((bcn_bool)0)

/* ---- enums: named, explicit + non-contiguous ------------------------------------------------- */
typedef enum {
    BCN_OK        = 0,
    BCN_ERR_RANGE = 1,
    BCN_ERR_NULL  = 2,
    BCN_ERR_FULL  = 3,
    BCN_ERR_EMPTY = 4,
    BCN_ERR_STATE = 5
} bcn_status;

/* Non-contiguous values on purpose - the engine must enumerate the actual values, not 0..N. */
typedef enum {
    MODE_IDLE   = 0,
    MODE_ACTIVE = 10,
    MODE_FAULT  = 20,
    MODE_SLEEP  = 30
} bcn_mode;

typedef enum {
    DIR_NONE  = 0,
    DIR_UP    = 1,
    DIR_DOWN  = -1
} bcn_dir;

/* ---- a bitfield record ----------------------------------------------------------------------- */
typedef struct {
    bcn_u8 ready    : 1;
    bcn_u8 error    : 1;
    bcn_u8 calibrated : 1;
    bcn_u8 channel  : 3;   /* 0..7 */
    bcn_u8 reserved : 2;
} bcn_flags;

/* ---- simple struct --------------------------------------------------------------------------- */
typedef struct {
    bcn_i32 x;
    bcn_i32 y;
    bcn_i32 z;
} bcn_vec3;

/* ---- nested struct (holds a bitfield record and a simple struct) ----------------------------- */
typedef struct {
    bcn_u16   id;
    bcn_flags flags;       /* nested bitfield record */
    bcn_vec3  offset;      /* nested simple struct   */
} bcn_descriptor;

/* ---- tagged (discriminated) union ------------------------------------------------------------ */
typedef enum {
    VAL_NONE  = 0,
    VAL_INT   = 1,
    VAL_FIXED = 2,
    VAL_VEC   = 3
} bcn_val_kind;

typedef struct {
    bcn_val_kind kind;     /* discriminator: which member of `as` is live */
    union {
        bcn_i32   i;
        bcn_fixed q;
        bcn_vec3  v;
    } as;
} bcn_variant;

/* ---- self-referential struct (intrusive singly-linked list node) ----------------------------- */
typedef struct bcn_node {
    bcn_i32          value;
    struct bcn_node *next;   /* self-reference */
} bcn_node;

/* ---- function pointer typedefs --------------------------------------------------------------- */
/* A predicate over an integer - used as a param and in tables. */
typedef bcn_bool (*bcn_predicate)(bcn_i32 value);
/* A unary transform - used for indirect application. */
typedef bcn_i32 (*bcn_transform)(bcn_i32 value);

#endif /* BEACON_TYPES_H */
