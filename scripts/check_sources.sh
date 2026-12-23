#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Static repository checks that do not require a compiler:
#   1. every first-party source file carries an SPDX identifier
#   2. core/, ports/ and first-party code under drivers/ include only what
#      their layer may use: an allow-list, so a header nobody thought of is
#      refused rather than let through; and the directories of core/ only
#      those that come before them, so no circle can form between them
#   3. no pin or I2C-address literal is hardcoded outside a platform's own
#      board_config.h
#
# Run locally with: ./scripts/check_sources.sh
# The include check (section 2) and the pin-literal check (section 3) each
# have their own fixture-driven test:
#   ./scripts/tests/test_include_check.sh
#   ./scripts/tests/test_pin_literal_check.sh

set -uo pipefail

red()  { printf '\033[31m%s\033[0m\n' "$*"; }
green(){ printf '\033[32m%s\033[0m\n' "$*"; }

# Paths holding vendored third-party code. Their original license headers must
# stay untouched, so they are exempt from every check below, including the
# pin-literal one: drivers/*/vendor/ will arrive in phase 3 full of raw
# register addresses that are not this project's pins to name.
EXCLUDE=(
    -not -path './*/third_party/*'
    -not -path './third_party/*'
    -not -path '*/vendor/*'
    # ESP-IDF's component manager fetches dependencies into
    # managed_components/ inside the app directory, which lands under apps/
    # and therefore inside this scan. It is third-party source this
    # repository does not author, does not commit (see CLAUDE.md's "Never
    # commit") and must not hold to its own SPDX or pin-literal rules --
    # exactly like vendor/ above. Added when the display backend became a
    # managed component (docs/adr/0007-epaper-backend.md): without it the
    # SPDX check fires on every example EPDiy ships.
    -not -path '*/managed_components/*'
    -not -path '*/build/*'
    -not -path '*/build-*/*'
    -not -path '*/cmake-build-*/*'
    -not -name '*.generated.*'
)

# Populates the global DIRS array with the source directories that exist
# under $1 (default: the current directory). Factored out from a plain
# top-level loop so scripts/tests/test_pin_literal_check.sh can point it at a
# fixture tree instead of the real repository and exercise the exact same
# directory-selection logic the real run uses. Keeps the root in HAC_ROOT_DIR
# for the include check, which looks headers up under it.
hac_populate_dirs() {
    local root="${1:-.}"
    HAC_ROOT_DIR="$root"
    DIRS=()
    local d
    for d in ports core drivers platform apps tests; do
        [ -d "$root/$d" ] && DIRS+=("$root/$d")
    done
}

# Prints NUL-delimited paths of every first-party source file under the
# current DIRS, applying the same vendored/generated-file exclusions the
# SPDX check has always used. Shared by sections 1 and 3 (and by the
# pin-literal check's own test) so the two checks can never silently
# disagree about which files they scan.
hac_find_source_files() {
    [ ${#DIRS[@]} -eq 0 ] && return 0
    find "${DIRS[@]}" \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.hpp' \) \
         "${EXCLUDE[@]}" -print0
}

# Reads a NUL-delimited file list from stdin (as hac_find_source_files
# produces) and prints one "<file>: <line>" per pin or I2C-address literal
# found outside a platform's own board_config.h. A platform's board_config.h
# is where such a literal belongs, whichever platform it is -- adding a
# second platform is a supported scenario (docs/architecture.md section 11),
# so the exemption is by filename pattern, not by one fixed path.
#
# Reusing an existing BOARD_*_GPIO / BOARD_*_I2C_ADDRESS name elsewhere is the
# intended pattern and is never flagged: none of the patterns below can match
# an identifier, only a literal, because a C identifier cannot start with a
# digit.
#
# scripts/tests/fixtures/pin_literals/ carries one fixture per rule below,
# both a violation and (where a false positive is a real risk) the
# intended-reuse case that must stay clean -- see
# scripts/tests/test_pin_literal_check.sh.
pin_literal_violations() {
    local pattern
    pattern='GPIO_NUM_[0-9]+'
    pattern+='|#[[:space:]]*define[[:space:]]+[A-Z0-9_]*_(GPIO|I2C_ADDRESS)\b'
    # A bare numeric literal as the first argument of a gpio_*() call. Every
    # ESP-IDF gpio_* function takes the pin number first, so this needs no
    # per-function list; a legitimate BOARD_*_GPIO name can never start with
    # a digit, so this cannot mistake a named constant for a literal.
    pattern+='|\bgpio_[A-Za-z_]*\(\s*(0x[0-9A-Fa-f]+|[0-9]+)\b'
    # A bare numeric literal in the one argument position of the legacy I2C
    # driver (driver/i2c.h) that is genuinely a device address: the second
    # parameter of exactly these three functions. Deliberately NOT every
    # i2c_master_*() call -- i2c_master_write_byte()'s second argument is an
    # ordinary data byte written to the bus, not an address, and flagging it
    # would be exactly the kind of false positive that gets a check ignored.
    pattern+='|\bi2c_master_(write_to_device|read_from_device|write_read_device)'
    pattern+='\s*\(\s*[^,()]+,\s*(0x[0-9A-Fa-f]+|[0-9]+)\b'
    # The new i2c_master driver's own address field
    # (i2c_device_config_t::device_address, esp_driver_i2c/include/driver/
    # i2c_master.h), assigned a literal rather than a BOARD_*_I2C_ADDRESS
    # name.
    pattern+='|\.device_address\s*=\s*(0x[0-9A-Fa-f]+|[0-9]+)\b'

    local f hit line
    while IFS= read -r -d '' f; do
        if [[ "$f" =~ (^|/)platform/[^/]+/board_config\.h$ ]]; then
            continue
        fi
        hit=$(grep -En "$pattern" "$f") || continue
        while IFS= read -r line; do
            printf '%s: %s\n' "$f" "$line"
        done <<< "$hit"
    done
}

# The C library headers core/, ports/ and drivers/ may include: types, memory
# and arithmetic, nothing that does input or output, reads a clock or
# allocates. Extend it only with a header of that kind.
HAC_LIBC_HEADERS='math.h stdbool.h stddef.h stdint.h string.h'

# The headers of core/ that ports/ may include: the measurement types
# port_sensor.h and port_power.h carry, and the framebuffer port_display.h
# hands over. A port that needs another has the dependency the wrong way round.
HAC_CORE_HEADERS_FOR_PORTS='domain/measurement.h frame/framebuffer.h'

# The directories of core/, with ports/ among them, in the one order they
# depend in: each may include its own headers and those of the ones before it,
# never of one after it (docs/adr/0046). ports/ itself takes from core/ only
# the headers listed above. A new directory needs its place here first.
HAC_CORE_ORDER='domain text frame ports ui sensing recording reporting app'

# The one header of core/ a driver may include (docs/adr/0014).
HAC_CORE_HEADERS_FOR_DRIVERS='domain/measurement.h'

# Bosch's BSEC2 headers, by name: they are never in this repository
# (docs/adr/0020-bsec-iaq.md), so they cannot be looked up in it. The BME68x
# driver alone uses them.
HAC_BSEC_HEADERS='bsec_datatypes.h bsec_iaq.h bsec_interface_multi.h'

# Whether the word $1 is one of the space-separated words of $2.
hac_listed() {
    [[ " $2 " == *" $1 "* ]]
}

# Whether $1 may include $2, both directories of HAC_CORE_ORDER.
core_may_use() {
    local dir found=1
    for dir in $HAC_CORE_ORDER; do
        [ "$dir" = "$2" ] && found=0
        [ "$dir" = "$1" ] && return "$found"
    done
    return 1
}

# Whether the file $1 (relative to HAC_ROOT_DIR) may include $3, written in
# the kind of brackets $2 ('<' or '"'). A quoted header must exist where its
# layer allows it: "adp_i2c.h" is refused in core/ because neither core/ nor
# ports/ has one, without this script knowing that name.
include_allowed() {
    local file="$1" bracket="$2" name="$3" root="$HAC_ROOT_DIR" chip dir
    if [ "$bracket" = '<' ]; then
        hac_listed "$name" "$HAC_LIBC_HEADERS"
        return
    fi
    # Headers only, and by name: core/../platform/ exists as well.
    [[ "$name" == *.h && "/$name" != */../* ]] || return 1
    if [[ "$file" == core/* ]]; then
        dir="${file#core/}"
        dir="${dir%%/*}"
        if [ -f "$root/ports/$name" ]; then
            core_may_use "$dir" ports
        else
            [ -f "$root/core/$name" ] && core_may_use "$dir" "${name%%/*}"
        fi
        return
    fi
    [ -f "$root/ports/$name" ] && return 0
    case "$file" in
        ports/*)
            hac_listed "$name" "$HAC_CORE_HEADERS_FOR_PORTS"
            ;;
        drivers/*)
            chip="${file#drivers/}"
            chip="${chip%%/*}"
            hac_listed "$name" "$HAC_CORE_HEADERS_FOR_DRIVERS" ||
                [ -f "$root/drivers/$name" ] ||
                [ -f "$root/drivers/$chip/$name" ] ||
                [ -f "$root/drivers/$chip/vendor/$name" ] ||
                { [ "$chip" = bme68x ] && hac_listed "$name" "$HAC_BSEC_HEADERS"; }
            ;;
    esac
}

# Prints one "<file>: <line>" per include in core/, ports/ and drivers/ that
# its layer may not use. It finds its files itself, because it exempts less
# than hac_find_source_files does: generated files are checked too, and
# "vendor" is an exemption under drivers/ alone.
#
# scripts/tests/fixtures/includes/ carries the violations, the includes that
# must stay clean, vendored code and an adapter -- see
# scripts/tests/test_include_check.sh.
include_violations() {
    local root="$HAC_ROOT_DIR" dirs=() d
    for d in core ports drivers; do
        [ -d "$root/$d" ] && dirs+=("$root/$d")
    done
    [ ${#dirs[@]} -eq 0 ] && return 0

    local hit='^([^:]+):([0-9]+:(.*))$'
    local include='^[[:space:]]*#[[:space:]]*include[[:space:]]*([<"])([^>"]+)[>"]'
    local entry file line text
    while IFS= read -r entry; do
        [[ "$entry" =~ $hit ]] || continue
        file="${BASH_REMATCH[1]}" line="${BASH_REMATCH[2]}" text="${BASH_REMATCH[3]}"
        # What does not parse as <header> or "header" -- a macro's name,
        # #include_next, #import -- cannot be judged and is refused.
        if [[ "$text" =~ $include ]] &&
            include_allowed "${file#"$root"/}" "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}"; then
            continue
        fi
        printf '%s: %s\n' "$file" "$line"
    done < <(find "${dirs[@]}" \( -name '*.c' -o -name '*.h' -o -name '*.cpp' -o -name '*.hpp' \) \
                  -not -path "$root/drivers/*/vendor/*" -print0 |
             xargs -0 --no-run-if-empty grep -HnE '^[[:space:]]*#[[:space:]]*(include|import)')
}

run_checks() {
    local STATUS=0

    # -----------------------------------------------------------------------
    # 1. SPDX headers
    # -----------------------------------------------------------------------
    if [ ${#DIRS[@]} -eq 0 ]; then
        echo "No source directories yet, skipping the SPDX check."
    else
        local missing=()
        local f
        while IFS= read -r -d '' f; do
            head -n 5 "$f" | grep -q 'SPDX-License-Identifier' || missing+=("$f")
        done < <(hac_find_source_files)

        if [ ${#missing[@]} -gt 0 ]; then
            red "Missing 'SPDX-License-Identifier' in the first 5 lines:"
            printf '  %s\n' "${missing[@]}"
            echo
            echo "Add this as the first line of each file, before the include guard:"
            echo "  // SPDX-License-Identifier: Apache-2.0"
            STATUS=1
        else
            green "SPDX headers: OK"
        fi
    fi

    # -----------------------------------------------------------------------
    # 2. Layering: what core/, ports/ and drivers/ may include
    # -----------------------------------------------------------------------
    if [ ${#DIRS[@]} -gt 0 ]; then
        local leaks
        leaks=$(include_violations)
        if [ -n "$leaks" ]; then
            red "Includes a layer may not use:"
            printf '%s\n' "$leaks" | sed 's/^/  /'
            echo
            echo "All three layers: ports/*.h and, of the C library, <${HAC_LIBC_HEADERS// />, <}>."
            echo "core/ also its own headers, by their path from core/ (\"ui/gfx.h\"), each"
            echo "directory those of itself and of the ones before it: ${HAC_CORE_ORDER// /, }."
            echo "ports/ also, of core/: ${HAC_CORE_HEADERS_FOR_PORTS// /, }."
            echo "drivers/ also their own and vendor/ headers and, of core/: ${HAC_CORE_HEADERS_FOR_DRIVERS// /, }."
            echo "Anything else goes behind a port in ports/, implemented under platform/ --"
            echo "see CLAUDE.md's layering rules."
            STATUS=1
        else
            green "Layering of core/, ports/ and drivers/: OK"
        fi
    fi

    # -----------------------------------------------------------------------
    # 3. Pins and I2C addresses live in board_config.h and nowhere else
    # -----------------------------------------------------------------------
    if [ -d platform ]; then
        local pin_leaks=()
        local line
        while IFS= read -r line; do
            pin_leaks+=("$line")
        done < <(hac_find_source_files | pin_literal_violations)

        if [ ${#pin_leaks[@]} -gt 0 ]; then
            red "Pin or I2C-address literal found outside a platform's board_config.h:"
            printf '  %s\n' "${pin_leaks[@]}"
            echo
            echo "Add it to the platform's board_config.h as a named BOARD_*_GPIO (or"
            echo "BOARD_*_I2C_ADDRESS) constant and reference that name here instead --"
            echo "see CLAUDE.md: nothing else may hardcode a pin."
            STATUS=1
        else
            green "Pin literals: OK"
        fi
    fi

    return $STATUS
}

# Guards direct execution vs. being sourced: scripts/tests/test_pin_literal_check.sh
# and test_include_check.sh source this file to run its functions against
# their own fixture trees, without running the real checks against the
# repository or exiting the test's own shell.
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
    cd "$(dirname "$0")/.."
    hac_populate_dirs "."
    run_checks
    exit $?
fi
