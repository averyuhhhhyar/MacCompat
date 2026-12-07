// SPDX-License-Identifier: GPL-3.0-or-later
// Distinct payloads let the consumers distinguish replay, live delivery and an
// image with Swift sections but without the ObjC image-info marker.
#if MARKER != 100
.section __TEXT,__swift5_protos
.long MARKER
#endif
.section __TEXT,__swift5_proto
.long MARKER+1
.section __TEXT,__swift5_types
.long MARKER+2
.section __TEXT,__swift5_replace
.long MARKER+3
.section __TEXT,__swift5_acfuncs
.long MARKER+4
#if MARKER == 200
.section __TEXT,__swift5_replac2
.long MARKER+5
#endif
