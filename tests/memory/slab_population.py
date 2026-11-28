# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate the shared allocator population fixture and its separate ledgers."""

import copy


PAGE_BYTES = 4096
PHASES = {
    "fill-live-set": (1024, 187520),
    "free-short-lived-half": (512, 84992),
    "replace-short-lived-half": (512, 187520),
    "release-all": (1024, 0),
}
DRAIN_PHASES = ("before-drain", "after-drain")
CLASS_FIELDS = (
    "backing_allocations", "backing_releases", "live_slots", "cached_slots",
    "partial_slabs", "full_slabs", "empty_slabs",
)
PAGE_FIELDS = CLASS_FIELDS[-3:]
LEDGER_FIELDS = (
    "reserved_ranges", "mapped_ranges", "owned_frames", "mapped_owned_frames",
    "allocated_physical_frames", "backing_allocations", "backing_releases",
)
RECORDS = {
    "population_phase": ("phase",
        ("operations", "elapsed_ns", "live_requested_bytes",
         "heap_used_payload_bytes", "heap_free_payload_bytes",
         "heap_largest_free_block_bytes", "heap_free_block_count",
         "heap_mapped_virtual_bytes", "heap_total_payload_bytes",
         "slab_free_slot_capacity_bytes", "slab_cached_slot_capacity_bytes",
         "slab_backing_bytes")),
    "population_resources": ("resources",
        ("heap_used_payload_bytes", "heap_total_payload_bytes",
         "heap_mapped_virtual_bytes", *CLASS_FIELDS, "classifier_retained_bytes")),
    "population_classifier": ("classifier",
        ("retained_payload_bytes", "peak_payload_bytes")),
    "population_backing": ("backing", LEDGER_FIELDS),
}


def payload_checksum():
    requests = (16, 32, 72, 128, 192, 256, 384, 385)
    checksum = 0
    for index in range(1024):
        request = requests[index % len(requests)]
        tag = (index * 37 + request) & 0xff
        checksum += (tag << 8) | (tag ^ 0xa7)
        if index & 1:
            replacement_tag = (tag + 53) & 0xff
            checksum += (replacement_tag << 8) | (replacement_tag ^ 0xa7)
    return checksum


def _counters(fields, values):
    if len(fields) != len(values):
        raise ValueError("wrong population counter count")
    numbers = list(map(int, values))
    if any(number < 0 for number in numbers):
        raise ValueError("negative population counter")
    return dict(zip(fields, numbers))


def _add(records, key, value):
    if key in records:
        raise ValueError(f"duplicate population record {key}")
    records[key] = value


def parse_population(lines, mode, cache_capacity=2, refill_batch=2):
    result = {key: {} for key in ("phase", "resources", "classifier",
                                  "backing", "classes")}
    for line in lines:
        kind, *fields = line.split(",")
        if kind == "cache_configuration":
            if (mode not in ("cpu-slab", "public-api") or len(fields) != 5 or
                    list(map(int, fields[:2])) != [cache_capacity, refill_batch]):
                raise ValueError("population per-CPU cache configuration mismatch")
            _add(result, "cache_configuration", list(map(int, fields)))
            continue
        if not fields or fields.pop(0) != mode:
            raise ValueError("population mode mismatch")
        if kind in RECORDS and fields:
            key, counters = RECORDS[kind]
            phase, *values = fields
            _add(result[key], phase, _counters(counters, values))
        elif kind == "population_class" and len(fields) >= 2:
            phase, index, *values = fields
            counters = _counters(("class_size", *CLASS_FIELDS), values)
            _add(result["classes"].setdefault(phase, {}), int(index), counters)
        elif kind == "population_drain" and len(fields) == 1:
            _add(result, "drained_cache_objects", int(fields[0]))
        elif kind == "population_result" and len(fields) == 2:
            _add(result, "object_count", int(fields[0]))
            _add(result, "checksum", int(fields[1]))
        else:
            raise ValueError(f"malformed population record {line!r}")
    result["phases"] = [dict(record, phase=name)
                        for name, record in result.pop("phase").items()]
    validate_population_result(mode, result)
    return result


def _check_backing(ledger, slab_pages, heap_bytes):
    if heap_bytes % PAGE_BYTES:
        raise ValueError("heap mapped extent is not page aligned")
    if any(ledger[field] != slab_pages for field in LEDGER_FIELDS[:4]):
        raise ValueError("slab range and owned-frame counts disagree with allocator")
    if ledger["allocated_physical_frames"] != heap_bytes // PAGE_BYTES + slab_pages:
        raise ValueError("physical frames disagree with heap and slab mappings")
    if ledger["backing_allocations"] - ledger["backing_releases"] != slab_pages:
        raise ValueError("allocator slab acquisition and release counters disagree with backing")


def validate_population_result(mode, result):
    if mode not in ("heap", "slab", "cpu-slab", "public-api"):
        raise ValueError("unknown population allocator mode")
    if ([row["phase"] for row in result["phases"]] != list(PHASES) or
            result.get("object_count") != 1024 or
            result.get("checksum") != payload_checksum()):
        raise ValueError("population phases or payload checksum are invalid")
    if (set(result["resources"]) != set(DRAIN_PHASES) or
            set(result["classifier"]) != set(DRAIN_PHASES) or
            set(result["backing"]) != set(PHASES) | set(DRAIN_PHASES)):
        raise ValueError("missing population resource or backing evidence")
    classes = result["classes"]
    if mode == "heap":
        if classes:
            raise ValueError("heap mode unexpectedly used slab classes")
    elif set(classes) != set(DRAIN_PHASES) or any(
            set(rows) != set(range(20)) for rows in classes.values()):
        raise ValueError("slab population lacks per-class backing accounting")

    for record in result["phases"]:
        phase = record["phase"]
        operations, live_requested = PHASES[phase]
        used = record["heap_used_payload_bytes"]
        free = record["heap_free_payload_bytes"]
        mapped = record["heap_mapped_virtual_bytes"]
        slab_backing = record["slab_backing_bytes"]
        if (record["operations"] != operations or
                record["live_requested_bytes"] != live_requested or
                record["elapsed_ns"] <= 0 or
                used + free != record["heap_total_payload_bytes"] or
                record["heap_largest_free_block_bytes"] > free or
                (free == 0) != (record["heap_free_block_count"] == 0) or
                mapped < record["heap_total_payload_bytes"] or
                slab_backing % PAGE_BYTES or
                min(record["slab_free_slot_capacity_bytes"],
                    record["slab_cached_slot_capacity_bytes"], slab_backing) < 0 or
                record["slab_free_slot_capacity_bytes"] +
                    record["slab_cached_slot_capacity_bytes"] > slab_backing):
            raise ValueError("population fragmentation accounting is inconsistent")
        if mode == "heap" and slab_backing != 0:
            raise ValueError("heap phase reported slab-owned capacity")
        _check_backing(result["backing"][phase], slab_backing // PAGE_BYTES, mapped)

    for phase in DRAIN_PHASES:
        resources = result["resources"][phase]
        ledger = result["backing"][phase]
        mapped = resources["heap_mapped_virtual_bytes"]
        total = resources["heap_total_payload_bytes"]
        used = resources["heap_used_payload_bytes"]
        classifier = result["classifier"][phase]
        if used > total or mapped < total:
            raise ValueError("population heap resource counters are impossible")
        if (classifier["retained_payload_bytes"] !=
                resources["classifier_retained_bytes"] or
                classifier["retained_payload_bytes"] > used or
                classifier["retained_payload_bytes"] > classifier["peak_payload_bytes"]):
            raise ValueError("classifier memory accounting is inconsistent")
        _check_backing(ledger, sum(resources[field] for field in PAGE_FIELDS), mapped)
        if any(resources[field] != ledger[field] for field in CLASS_FIELDS[:2]):
            raise ValueError("drain backing counters disagree")
        if any(resources[field] != sum(row[field] for row in classes.get(phase, {}).values())
               for field in CLASS_FIELDS):
            raise ValueError("class counters disagree with population totals")
        for row in classes.get(phase, {}).values():
            if (row["backing_allocations"] - row["backing_releases"] !=
                    sum(row[field] for field in PAGE_FIELDS)):
                raise ValueError("class slab acquisition and release counters disagree")

    before = result["resources"]["before-drain"]
    after = result["resources"]["after-drain"]
    if before["heap_mapped_virtual_bytes"] != after["heap_mapped_virtual_bytes"]:
        raise ValueError("draining unexpectedly changed mapped heap extent")
    if result["backing"]["release-all"] != result["backing"]["before-drain"]:
        raise ValueError("resources changed between release and drain snapshots")
    if any(after[field] != 0 for field in CLASS_FIELDS[2:]):
        raise ValueError("population drain left slab ownership behind")
    if mode == "heap":
        if any(row["heap_used_payload_bytes"] or row["classifier_retained_bytes"]
               for row in (before, after)):
            raise ValueError("heap mode reported live payload or classifier ownership")
    else:
        if before["classifier_retained_bytes"] == 0 or before["live_slots"] != 0:
            raise ValueError("missing classifier ownership or caller objects still live")
    if mode in ("heap", "slab"):
        if any(before[field] != 0 for field in CLASS_FIELDS[2:]) or "drained_cache_objects" in result:
            raise ValueError("heap or shared-slab mode retained cached ownership")
    elif (before["cached_slots"] == 0 or before["partial_slabs"] == 0 or
            before["full_slabs"] or before["empty_slabs"] or
            result.get("drained_cache_objects") != before["cached_slots"]):
        raise ValueError("per-CPU retained ownership is inconsistent")


def validate_population_negative_controls(result):
    validate_population_result("cpu-slab", result)
    bad_drain = copy.deepcopy(result)
    bad_drain["resources"]["after-drain"]["cached_slots"] += 1
    bad_capacity = copy.deepcopy(result)
    row = bad_capacity["phases"][1]
    row["slab_free_slot_capacity_bytes"] = row["slab_backing_bytes"] + 1
    controls = [bad_drain, bad_capacity,
                dict(result, checksum=result["checksum"] ^ 1)]
    for field in LEDGER_FIELDS:
        bad = copy.deepcopy(result)
        bad["backing"]["fill-live-set"][field] += 1
        controls.append(bad)
    for bad in controls:
        try:
            validate_population_result("cpu-slab", bad)
        except ValueError:
            continue
        raise ValueError("invalid population evidence was accepted")
