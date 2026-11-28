#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise regular-file GPT generation, naming, and corruption rejection."""
from pathlib import Path
import struct
import tempfile
import sys
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import gpt_image

SECTORS = 264225
PARTITIONS = (
    ('MANGROVE_ESP', gpt_image.ESP_GUID, 2048, 133119),
    ('MANGROVE_ROOT', gpt_image.LINUX_FILESYSTEM_GUID, 133120, 264191),
)


def write_entries(image, mutate):
    """Publish the same altered, CRC-valid entries in both GPT copies."""
    with image.open('r+b') as stream:
        stream.seek(2 * 512)
        entries = bytearray(stream.read(128 * 128))
        mutate(entries)
        for lba in (2, SECTORS - 33):
            stream.seek(lba * 512)
            stream.write(entries)
        for lba in (1, SECTORS - 1):
            stream.seek(lba * 512)
            header = bytearray(stream.read(512))
            struct.pack_into('<I', header, 88, zlib.crc32(entries))
            struct.pack_into('<I', header, 16, 0)
            struct.pack_into('<I', header, 16, zlib.crc32(header[:92]))
            stream.seek(lba * 512)
            stream.write(header)


def assert_value_error(operation, message):
    try:
        operation()
    except ValueError:
        return
    raise AssertionError(message)


def main():
    with tempfile.TemporaryDirectory(prefix='mangrove-gpt-') as directory:
        image = Path(directory) / 'virtual-disk.img'
        with image.open('wb') as output:
            output.truncate(SECTORS * gpt_image.SECTOR_BYTES)
        gpt_image.write_gpt(image, PARTITIONS)
        expected = tuple((name, first, last, type_guid)
                         for name, type_guid, first, last in PARTITIONS)
        if gpt_image.verify_gpt(image) != expected:
            raise AssertionError('new GPT layout differs from requested partitions')

        before = gpt_image.verify_gpt(image)
        invalid = [('BAD', '00000000-0000-0000-0000-000000000000', 2048, 133119)]
        assert_value_error(lambda: gpt_image.write_gpt(image, invalid),
                           'a zero partition type GUID was accepted')
        assert_value_error(lambda: gpt_image.set_partition_names(image, {1: 'BAD\0'}),
                           'a partition name with NUL was accepted')
        assert gpt_image.verify_gpt(image) == before
        gpt_image.set_partition_names(image, {1: 'ESP_RENAMED'})
        renamed = gpt_image.verify_gpt(image)
        if (renamed[0][0] != 'ESP_RENAMED' or renamed[1] != before[1] or
                renamed[0][1:] != before[0][1:]):
            raise AssertionError('GPT rename changed partition geometry or type')

        def sparse_entries(entries):
            # Entries can be reordered, and the partition number is the slot.
            entries[:128], entries[256:384] = entries[128:256], entries[:128]
            entries[128:256] = bytes(128)

        write_entries(image, sparse_entries)
        assert gpt_image.verify_gpt(image) == (renamed[1], renamed[0])
        with image.open('rb') as stream:
            original = stream.read(34 * 512)
        assert_value_error(lambda: gpt_image.set_partition_names(image, {2: 'UNUSED'}),
                           'GPT rename accepted an unused partition slot')
        with image.open('rb') as stream:
            assert stream.read(len(original)) == original
        gpt_image.set_partition_names(image, {3: 'SLOT_THREE'})
        assert gpt_image.verify_gpt(image) == (renamed[1], ('SLOT_THREE', *renamed[0][1:]))
        with image.open('rb') as stream:
            updated = stream.read(len(original))
        name_offset = 2 * 512 + 2 * 128 + 56
        # Only the two CRC fields and the intended name may change.
        fields = ((1 * 512 + 16, 4), (1 * 512 + 88, 4), (name_offset, 72))
        normalized = bytearray(updated)
        for offset, width in fields:
            normalized[offset:offset + width] = original[offset:offset + width]
        assert normalized == original

        write_entries(image, lambda entries: struct.pack_into('<Q', entries, 40, SECTORS - 33))
        assert_value_error(lambda: gpt_image.verify_gpt(image),
                           'a CRC-valid partition overlapping the backup GPT was accepted')

        gpt_image.write_gpt(image, PARTITIONS)
        with image.open('r+b') as output:
            output.seek((SECTORS - 1) * gpt_image.SECTOR_BYTES)
            output.write(b'BROKEN!!')
        assert_value_error(lambda: gpt_image.verify_gpt(image),
                           'corrupt backup GPT was accepted')
    print('GPT virtual image generation, rename preservation, and corruption rejection passed')


if __name__ == '__main__':
    main()
