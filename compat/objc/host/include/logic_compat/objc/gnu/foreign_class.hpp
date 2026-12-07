// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/gnu/runtime_api.hpp>

// Host-only, available with LOGIC_GNUSTEP_FOREIGN_ISA. The caller exclusively
// owns a prepared, resolved but unregistered NSObject subclass. The two
// foreign addresses must be validated, readable class records in a live image.
// All records, IMPs and their dependencies must remain owned through process
// exit, including after an error later in launch. Borrowed images do not meet
// this contract. Success publishes one final pair per process, irreversibly:
// native Class inputs/results are GNU handles. Only the instance isa is foreign.
// No class methods, indexed allocation, .cxx_construct, custom RR/forwarding
// or general object returns. Associations and @synchronized(instance) require
// installing a hidden class; creating either aborts rather than replacing the isa.
// Native-callable instance IMPs take scalar user arguments and return
// scalars/void, except -init, which must return the initialized instance or nil.
extern "C"
{
    BOOL maccompat_register_foreign(Class native, Class guest, Class guest_meta);

    // Exact Class-domain queries; Nil for nonmembers. Never use an unconverted
    // guest class/metaclass as a native receiver, argument or returned Class.
    Class maccompat_native_class(Class guest);
    Class maccompat_guest_class(Class native);
}
