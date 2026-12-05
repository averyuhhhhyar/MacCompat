// SPDX-License-Identifier: GPL-3.0-or-later
#include <sys/prctl.h>

namespace
{

// Each expected abort otherwise waits about a second for the host's piped
// core handler, which ignores RLIMIT_CORE. Death-test children inherit this.
[[maybe_unused]] const int core_dumps_disabled = prctl(PR_SET_DUMPABLE, 0);

} // namespace
