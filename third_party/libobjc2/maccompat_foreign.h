/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 MacCompat contributors. See COPYING for the MIT terms.
 */
#ifndef MACCOMPAT_FOREIGN_H
#define MACCOMPAT_FOREIGN_H
#ifdef MACCOMPAT_FOREIGN_ISA

struct maccompat_foreign_pair
{
	Class guest, guest_meta;
	Class native, native_meta;
};

extern PRIVATE const struct maccompat_foreign_pair *maccompat_foreign;
extern PRIVATE uintptr_t maccompat_guest_isa;
extern PRIVATE uintptr_t maccompat_guest_metaclass;
extern PRIVATE uintptr_t maccompat_native_isa;
PRIVATE __attribute__((noreturn)) void maccompat_invalid_receiver(void);
PRIVATE Class maccompat_await_raw_isa(void);
PRIVATE const struct maccompat_foreign_pair *maccompat_published_pair(void);
PRIVATE BOOL maccompat_is_foreign_method(Method method);

static inline const struct maccompat_foreign_pair *foreignPair(void)
{
	return __atomic_load_n(&maccompat_foreign, __ATOMIC_ACQUIRE);
}

static inline Class nativeClassForRawIsa(Class raw)
{
	if (UNLIKELY((uintptr_t)raw == __atomic_load_n(&maccompat_guest_isa, __ATOMIC_ACQUIRE)))
	{
		return (Class)__atomic_load_n(&maccompat_native_isa, __ATOMIC_RELAXED);
	}
	if (UNLIKELY((uintptr_t)raw == __atomic_load_n(&maccompat_guest_metaclass, __ATOMIC_ACQUIRE)))
	{
		maccompat_invalid_receiver();
	}
	return raw;
}

static inline Class rawIsaForNativeClass(Class cls)
{
	const struct maccompat_foreign_pair *pair = foreignPair();
	if (pair)
	{
		if (cls == pair->native) { return pair->guest; }
		if (cls == pair->guest || cls == pair->guest_meta || cls == pair->native_meta) { return Nil; }
		return cls;
	}
	return UNLIKELY((uintptr_t)cls == __atomic_load_n(&maccompat_native_isa, __ATOMIC_ACQUIRE))
		? maccompat_await_raw_isa() : cls;
}

static inline const struct maccompat_foreign_pair *foreignPairForMutation(void)
{
	const struct maccompat_foreign_pair *pair = foreignPair();
	if (UNLIKELY(!pair && __atomic_load_n(&maccompat_native_isa, __ATOMIC_ACQUIRE) != UINTPTR_MAX))
	{
		pair = maccompat_published_pair();
	}
	return pair;
}

static inline BOOL pairContainsClass(const struct maccompat_foreign_pair *pair, Class cls)
{
	return cls == pair->native || cls == pair->native_meta || cls == pair->guest || cls == pair->guest_meta;
}

static inline BOOL isForeignPairMember(Class cls)
{
	const struct maccompat_foreign_pair *pair = foreignPairForMutation();
	return pair && pairContainsClass(pair, cls);
}

static inline BOOL isForeignGuestRecord(id obj)
{
	const struct maccompat_foreign_pair *pair = foreignPair();
	return pair && ((Class)obj == pair->guest || (Class)obj == pair->guest_meta);
}
#else
static inline Class nativeClassForRawIsa(Class raw) { return raw; }
static inline Class rawIsaForNativeClass(Class cls) { return cls; }
static inline BOOL isForeignPairMember(Class cls) { (void)cls; return NO; }
static inline BOOL isForeignGuestRecord(id obj) { (void)obj; return NO; }
static inline BOOL maccompat_is_foreign_method(Method method) { (void)method; return NO; }
#endif
#endif
