---
name: darling-source-reuse
description: Evaluate, attribute and test reusable Darling implementations and their pinned dependencies before porting or reimplementing a Darwin API.
---

1. Start with a named symbol and an observable test. Use local source first, then the
   [Darling repository](https://github.com/darlinghq/darling) and its
   [documentation](https://docs.darlinghq.org/). Trace definitions through submodules
   to their actual upstream commits; a forwarding stub is not an implementation.
2. Record repository URL, commit, paths, per-file licenses/headers, transitive
   dependencies, build assumptions and relevant tests. Distinguish Darling code from
   Apple-originated or other imported code. The top-level license alone is insufficient.
3. Prefer the working implementation if it meets the contract. Compare direct reuse,
   adapting a narrow boundary, or independent implementation when coupling/licensing
   prevents reuse. GPL-3.0-or-later and compatible licensing are acceptable; verify
   the actual terms and obligations for each component. See [GNU license compatibility](https://www.gnu.org/licenses/license-list.html).
4. On import, preserve notices and license texts, document exact upstream source
   and patches in `third_party/README.md`, and keep normal builds offline. Run the
   upstream behavioral test where practical and a project test through the actual
   caller; include an unsupported or failing case. Record differences from macOS.
