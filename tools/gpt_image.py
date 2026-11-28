#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write and verify GPT metadata in a disposable regular disk-image file."""
import os
import stat
import struct
import uuid
import zlib

SECTOR_BYTES = 512
ENTRY_COUNT = 128
ENTRY_BYTES = 128
ENTRY_ARRAY_BYTES = ENTRY_COUNT * ENTRY_BYTES
ENTRY_ARRAY_SECTORS = ENTRY_ARRAY_BYTES // SECTOR_BYTES
MIN_SECTORS = 2 * ENTRY_ARRAY_SECTORS + 4
ESP_GUID = 'c12a7328-f81f-11d2-ba4b-00a0c93ec93b'
LINUX_FILESYSTEM_GUID = '0fc63daf-8483-4772-8e79-3d69d8477de4'
BASIC_DATA_GUID = 'ebd0a0a2-b9e5-4433-87c0-68b6b72699c7'


def _encode_name(name):
    encoded = name.encode('utf-16le')
    if '\0' in name or len(encoded) > 72:
        raise ValueError('GPT name must fit in 36 UTF-16 code units without NUL')
    return encoded


def _header(current, alternate, first, last, disk_guid, entries_lba,
            entries_crc):
    header = bytearray(SECTOR_BYTES)
    header[:8] = b'EFI PART'
    struct.pack_into('<IIII', header, 8, 0x00010000, 92, 0, 0)
    struct.pack_into('<QQQQ', header, 24, current, alternate, first, last)
    header[56:72] = disk_guid.bytes_le
    struct.pack_into('<QIII', header, 72, entries_lba, ENTRY_COUNT,
                     ENTRY_BYTES, entries_crc)
    struct.pack_into('<I', header, 16, zlib.crc32(header[:92]))
    return bytes(header)


def write_gpt(path, partitions):
    """Write GPT to an already sized regular file and validate both copies.

    Each partition is a (name, type GUID, first LBA, last LBA) tuple.
    """
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('GPT output must be a regular disk-image file')
    size = path.stat().st_size
    if size % SECTOR_BYTES or size < MIN_SECTORS * SECTOR_BYTES:
        raise ValueError('GPT image size must be sector aligned and large enough')
    sectors = size // SECTOR_BYTES
    first_usable = ENTRY_ARRAY_SECTORS + 2
    last_usable = sectors - ENTRY_ARRAY_SECTORS - 2
    disk_guid = uuid.uuid4()
    entries = bytearray(ENTRY_ARRAY_BYTES)
    seen_guids = set()
    previous_last = first_usable - 1
    expected = []
    for index, (name, type_guid, first, last) in enumerate(partitions):
        if (not first_usable <= first <= last <= last_usable or
                first <= previous_last or index >= ENTRY_COUNT):
            raise ValueError('GPT partitions have invalid or overlapping bounds')
        partition_guid = uuid.uuid4()
        if partition_guid in seen_guids:
            raise ValueError('duplicate GPT partition GUID')
        seen_guids.add(partition_guid)
        encoded_name = _encode_name(name)
        type_id = uuid.UUID(type_guid)
        if type_id.int == 0:
            raise ValueError('GPT partition type GUID must be nonzero')
        expected.append((name, first, last, str(type_id)))
        offset = index * ENTRY_BYTES
        entry = memoryview(entries)[offset:offset + ENTRY_BYTES]
        entry[:16] = type_id.bytes_le
        entry[16:32] = partition_guid.bytes_le
        struct.pack_into('<QQQ', entry, 32, first, last, 0)
        entry[56:56 + len(encoded_name)] = encoded_name
        previous_last = last

    entries = bytes(entries)
    entries_crc = zlib.crc32(entries)
    backup_entries_lba = sectors - 1 - ENTRY_ARRAY_SECTORS
    primary = _header(1, sectors - 1, first_usable, last_usable, disk_guid,
                      2, entries_crc)
    backup = _header(sectors - 1, 1, first_usable, last_usable, disk_guid,
                     backup_entries_lba, entries_crc)
    mbr = bytearray(SECTOR_BYTES)
    mbr[446 + 4] = 0xee
    struct.pack_into('<II', mbr, 446 + 8, 1, min(sectors - 1, 0xffffffff))
    mbr[510:512] = b'\x55\xaa'
    with path.open('r+b') as image:
        info = os.fstat(image.fileno())
        if not stat.S_ISREG(info.st_mode) or info.st_size != size:
            raise ValueError('GPT output must remain a regular image of the requested size')
        image.seek(0)
        image.write(mbr)
        image.write(primary)
        image.write(entries)
        image.seek(backup_entries_lba * SECTOR_BYTES)
        image.write(entries)
        image.write(backup)
        image.flush()
        _, _, _, observed = _read_gpt(image)
        if list(observed.values()) != expected:
            raise ValueError('GPT partition list does not match requested layout')


def set_partition_names(path, names):
    """Rename selected entries while preserving the disk and partition IDs."""
    encoded_names = {index: _encode_name(name) for index, name in names.items()}
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('GPT output must be a regular disk-image file')
    with path.open('r+b') as image:
        sectors, headers, original_entries, observed = _read_gpt(image)
        if not names or any(index not in observed for index in names):
            raise ValueError('GPT partition name index does not identify a partition')
        entries = bytearray(original_entries)
        for index, encoded in encoded_names.items():
            start = (index - 1) * ENTRY_BYTES + 56
            entries[start:start + 72] = encoded.ljust(72, b'\0')
        if entries == original_entries:
            return
        backup_entries_lba = sectors - 1 - ENTRY_ARRAY_SECTORS
        checksum = zlib.crc32(entries)
        image.seek(2 * SECTOR_BYTES)
        image.write(entries)
        image.seek(backup_entries_lba * SECTOR_BYTES)
        image.write(entries)
        for lba, original in zip((1, sectors - 1), headers):
            header = bytearray(original)
            struct.pack_into('<I', header, 88, checksum)
            struct.pack_into('<I', header, 16, 0)
            struct.pack_into('<I', header, 16, zlib.crc32(header[:92]))
            image.seek(lba * SECTOR_BYTES)
            image.write(header)
        image.flush()
        _read_gpt(image)


def _read_gpt(image):
    info = os.fstat(image.fileno())
    size = info.st_size
    if not stat.S_ISREG(info.st_mode):
        raise ValueError('GPT input must be a regular disk-image file')
    if size % SECTOR_BYTES or size < MIN_SECTORS * SECTOR_BYTES:
        raise ValueError('GPT image size must be sector aligned and large enough')
    sectors = size // SECTOR_BYTES
    image.seek(0)
    mbr = image.read(SECTOR_BYTES)
    primary = image.read(SECTOR_BYTES)
    primary_entries = image.read(ENTRY_ARRAY_BYTES)
    backup_entries_lba = sectors - 1 - ENTRY_ARRAY_SECTORS
    image.seek(backup_entries_lba * SECTOR_BYTES)
    backup_entries = image.read(ENTRY_ARRAY_BYTES)
    backup = image.read(SECTOR_BYTES)
    if (any(len(part) != SECTOR_BYTES for part in (mbr, primary, backup)) or
            any(len(part) != ENTRY_ARRAY_BYTES for part in (primary_entries, backup_entries))):
        raise ValueError('short read of GPT metadata')
    if (mbr[510:512] != b'\x55\xaa' or mbr[450] != 0xee or
            struct.unpack_from('<II', mbr, 454) !=
            (1, min(sectors - 1, 0xffffffff))):
        raise ValueError('invalid GPT protective MBR')
    for value, current, alternate, entries_lba in (
            (primary, 1, sectors - 1, 2),
            (backup, sectors - 1, 1, backup_entries_lba)):
        header = bytearray(value)
        crc = struct.unpack_from('<I', header, 16)[0]
        struct.pack_into('<I', header, 16, 0)
        if (value[:8] != b'EFI PART' or
                struct.unpack_from('<III', value, 8) != (0x10000, 92, crc) or
                zlib.crc32(header[:92]) != crc or
                struct.unpack_from('<QQ', value, 24) != (current, alternate) or
                struct.unpack_from('<Q', value, 72)[0] != entries_lba or
                struct.unpack_from('<III', value, 80) !=
                (ENTRY_COUNT, ENTRY_BYTES, zlib.crc32(primary_entries))):
            raise ValueError('invalid GPT header or entry checksum')
    if primary_entries != backup_entries or primary[40:72] != backup[40:72]:
        raise ValueError('primary and backup GPT metadata disagree')

    first_usable, last_usable = struct.unpack_from('<QQ', primary, 40)
    if not ENTRY_ARRAY_SECTORS + 2 <= first_usable <= last_usable < backup_entries_lba:
        raise ValueError('GPT usable-sector range overlaps metadata or is invalid')
    observed = {}
    for index in range(ENTRY_COUNT):
        entry = primary_entries[index * ENTRY_BYTES:(index + 1) * ENTRY_BYTES]
        if entry[:16] == bytes(16):
            if entry != bytes(ENTRY_BYTES):
                raise ValueError('unused GPT entry contains data')
            continue
        first, last = struct.unpack_from('<QQ', entry, 32)
        if not first_usable <= first <= last <= last_usable:
            raise ValueError('GPT partition lies outside the usable-sector range')
        name = entry[56:128].decode('utf-16le').rstrip('\0')
        type_guid = str(uuid.UUID(bytes_le=entry[:16]))
        observed[index + 1] = (name, first, last, type_guid)
    bounds = sorted((first, last) for _, first, last, _ in observed.values())
    if any(left[1] >= right[0] for left, right in zip(bounds, bounds[1:])):
        raise ValueError('GPT partition bounds overlap')
    return sectors, (primary, backup), primary_entries, observed


def verify_gpt(path, expected_partitions=None):
    """Independently check headers, CRCs, protective MBR and partition table."""
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('GPT input must be a regular disk-image file')
    with path.open('rb') as image:
        _, _, _, observed = _read_gpt(image)
    partitions = tuple(observed.values())
    if expected_partitions is not None and partitions != tuple(expected_partitions):
        raise ValueError('GPT partition list does not match requested layout')
    return partitions


def main():
    import argparse
    from pathlib import Path

    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest='action', required=True)
    verify = actions.add_parser('verify', help='verify both GPT copies')
    verify.add_argument('image', type=Path)
    names = actions.add_parser('names', help='update GPT partition names')
    names.add_argument('image', type=Path)
    names.add_argument('values', nargs='+', metavar='INDEX=NAME')
    args = parser.parse_args()
    try:
        if args.action == 'verify':
            for name, first, last, type_guid in verify_gpt(args.image):
                print(f'{name}: {first}-{last} ({type_guid})')
        else:
            values = {}
            for value in args.values:
                index, separator, name = value.partition('=')
                if not separator or not index.isdecimal() or not name:
                    raise ValueError(f'invalid partition name: {value}')
                values[int(index)] = name
            set_partition_names(args.image, values)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
