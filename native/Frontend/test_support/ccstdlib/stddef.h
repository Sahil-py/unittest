#ifndef _CDI_STUB_STDDEF_H
#define _CDI_STUB_STDDEF_H
typedef unsigned int size_t;      /* TriCore: 32-bit */
typedef int          ptrdiff_t;
typedef unsigned short wchar_t;
#ifndef NULL
#define NULL ((void*)0)
#endif
#define offsetof(t, m) ((size_t)&(((t*)0)->m))
#endif
