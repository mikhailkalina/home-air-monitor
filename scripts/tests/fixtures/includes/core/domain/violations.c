// SPDX-License-Identifier: Apache-2.0
//
// The first directory of core/'s order: only its own headers. ports/ comes
// after it and includes it.

#include "app/thing.h"
#include "domain/measurement.h"  // its own: allowed
#include "port_clock.h"
