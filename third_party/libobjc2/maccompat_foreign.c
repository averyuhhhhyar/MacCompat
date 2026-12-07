/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 MacCompat contributors. See COPYING for the MIT terms.
 */
#include "class.h"
#include "lock.h"
#include "method.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

PRIVATE const struct maccompat_foreign_pair *maccompat_foreign;
PRIVATE uintptr_t maccompat_guest_isa = UINTPTR_MAX;
PRIVATE uintptr_t maccompat_guest_metaclass = UINTPTR_MAX;
PRIVATE uintptr_t maccompat_native_isa = UINTPTR_MAX;
static struct maccompat_foreign_pair registration;

static const char *after_type(const char *type)
{
	return type + 1 + strspn(type + 1, "0123456789");
}

static BOOL declares_selector(Class cls, const char *name)
{
	for (struct objc_method_list *list = cls->methods; list; list = list->next)
	{
		for (int i = 0; i < list->count; ++i)
		{
			Method other = method_at_index(list, i);
			if (strcmp(sel_getName(other->selector), name) == 0) { return YES; }
		}
	}
	return NO;
}

static BOOL supported_instance_methods(Class native, Class root)
{
	const char *scalars = "BcCsSiIlLqQfd";
	for (struct objc_method_list *list = native->methods; list; list = list->next)
	{
		for (int i = 0; i < list->count; ++i)
		{
			Method method = method_at_index(list, i);
			const char *name = sel_getName(method->selector);
			const char *type = method->types;
			if (strcmp(name, ".cxx_construct") == 0) { return NO; }
			BOOL init = strcmp(name, "init") == 0;
			BOOL destruct = strcmp(name, ".cxx_destruct") == 0;
			if (!init && !destruct && declares_selector(root, name)) { return NO; }
			if (!type || !*type) { return NO; }
			if (init && *type != '@') { return NO; }
			if (destruct && *type != 'v') { return NO; }
			if (!init && *type != 'v' && !strchr(scalars, *type)) { return NO; }
			type = after_type(type);
			if (*type != '@') { return NO; }
			type = after_type(type);
			if (*type != ':') { return NO; }
			type = after_type(type);
			if ((init || destruct) && *type) { return NO; }
			while (*type)
			{
				if (!strchr(scalars, *type)) { return NO; }
				type = after_type(type);
			}
		}
	}
	return YES;
}

static BOOL overlaps_registered_pair(const struct maccompat_foreign_pair *pair)
{
	unsigned int count = 0;
	Class *classes = objc_copyClassList(&count);
	if (!classes) { return YES; }
	BOOL found = NO;
	for (unsigned int i = 0; i < count; ++i)
	{
		Class cls = classes[i];
		if (pairContainsClass(pair, cls) || pairContainsClass(pair, cls->isa))
		{
			found = YES;
			break;
		}
	}
	free(classes);
	return found;
}

static BOOL prepared_class(Class cls, BOOL metaclass)
{
	const unsigned long required = objc_class_flag_user_created | objc_class_flag_resolved |
	                               (metaclass ? objc_class_flag_meta : 0);
	const unsigned long mask = required | objc_class_flag_meta | objc_class_flag_initialized |
	                           objc_class_flag_hidden_class;
	return (cls->info & mask) == required && !cls->subclass_list && cls->name;
}

OBJC_PUBLIC BOOL maccompat_register_foreign(Class native, Class guest, Class guest_meta)
{
	if (!native || !guest || !guest_meta || guest == guest_meta ||
	    ((uintptr_t)native | (uintptr_t)guest | (uintptr_t)guest_meta) % sizeof(Class) != 0)
	{
		return NO;
	}
	LOCK_RUNTIME_FOR_SCOPE();
	if (foreignPair()) { return NO; }
	Class meta = native->isa;
	Class root = (Class)objc_lookUpClass("NSObject");
	const struct maccompat_foreign_pair pair = {guest, guest_meta, native, meta};
	if (!meta || !root || meta == native || guest == native || guest_meta == native ||
	    guest == meta || guest_meta == meta || native->super_class != root ||
	    meta->isa != root->isa || meta->super_class != root->isa ||
	    !prepared_class(native, NO) || !prepared_class(meta, YES) || meta->methods ||
	    native->instance_size < root->instance_size || native->instance_size > 16 * 1024 * 1024 ||
	    strcmp(native->name, meta->name) != 0 || objc_lookUpClass(native->name) ||
	    overlaps_registered_pair(&pair) || !supported_instance_methods(native, root))
	{
		return NO;
	}
	Class isa, meta_isa;
	memcpy(&isa, guest, sizeof(isa));
	memcpy(&meta_isa, guest_meta, sizeof(meta_isa));
	if (isa != guest_meta || meta_isa != root->isa) { return NO; }

	// The normal registrar finishes ivar offset storage before inserting the
	// name. Both classes are already resolved, so it cannot call a load hook.
	registration = pair;
	__atomic_store_n(&maccompat_native_isa, (uintptr_t)native, __ATOMIC_RELEASE);
	__atomic_store_n(&maccompat_guest_isa, (uintptr_t)guest, __ATOMIC_RELEASE);
	__atomic_store_n(&maccompat_guest_metaclass, (uintptr_t)guest_meta, __ATOMIC_RELEASE);
	objc_registerClassPair(native);
	__atomic_store_n(&maccompat_foreign, &registration, __ATOMIC_RELEASE);
	return YES;
}

const struct maccompat_foreign_pair *maccompat_published_pair(void)
{
	LOCK_RUNTIME_FOR_SCOPE();
	if (!foreignPair()) { abort(); }
	return &registration;
}

Class maccompat_await_raw_isa(void)
{
	return maccompat_published_pair()->guest;
}

BOOL maccompat_is_foreign_method(Method method)
{
	const struct maccompat_foreign_pair *pair = foreignPairForMutation();
	for (struct objc_method_list *list = pair ? pair->native->methods : NULL; list; list = list->next)
	{
		for (int i = 0; i < list->count; ++i)
		{
			if (method == method_at_index(list, i)) { return YES; }
		}
	}
	return NO;
}

OBJC_PUBLIC Class maccompat_native_class(Class cls)
{
	LOCK_RUNTIME_FOR_SCOPE();
	const struct maccompat_foreign_pair *pair = foreignPair();
	if (pair)
	{
		if (cls == pair->guest) { return pair->native; }
		if (cls == pair->guest_meta) { return pair->native_meta; }
	}
	return Nil;
}

void maccompat_invalid_receiver(void)
{
	fputs("libobjc2: guest class receiver requires native class conversion\n", stderr);
	abort();
}

OBJC_PUBLIC Class maccompat_guest_class(Class cls)
{
	LOCK_RUNTIME_FOR_SCOPE();
	const struct maccompat_foreign_pair *pair = foreignPair();
	if (pair)
	{
		if (cls == pair->native) { return pair->guest; }
		if (cls == pair->native_meta) { return pair->guest_meta; }
	}
	return Nil;
}
