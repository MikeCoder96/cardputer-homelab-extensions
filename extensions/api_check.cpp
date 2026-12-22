// Refuses to build against a firmware whose extension contract this library was not written for.

// PlatformIO only gives a library the include paths of libraries its own sources include. The
// framework headers in the firmware pull in M5GFX through this one, so name it here once for the
// whole library.
#include <M5Cardputer.h>

#include "extensions/framework/service_extension.h"

#ifndef HOMELAB_EXTENSION_API
#error "The firmware is too old: it does not declare HOMELAB_EXTENSION_API. Update it."
#endif

static_assert(HOMELAB_EXTENSION_API == 1,
              "This homelab-extensions release targets extension API 1. Use the release that "
              "matches your firmware (see the compatibility table in the README).");
