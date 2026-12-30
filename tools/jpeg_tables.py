#!/usr/bin/env python3
"""Generate src/jpeg/tables.h: tables that keep the frames small even for the worst screen.

Usage: tools/jpeg_tables.py > src/jpeg/tables.h (needs NumPy)

A block of 8x8 samples of the video holds 2x2 pixels of the screen (scale 4) or 4x4 pixels (scale 2), and each pixel is
either off or on. The Huffman tables are fitted to the blocks that take the most bits, instead of to typical photos.
"""

import heapq

import numpy as np

ZIGZAG = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
          28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54,
          47, 55, 62, 63]
DCT = np.array([[(np.sqrt(1 / 8) if u == 0 else 0.5) * np.cos((2 * x + 1) * u * np.pi / 16) for x in range(8)]
                for u in range(8)])

MAX_CODE_LENGTH = 16
LEVEL = 255  # the brightness that takes the most bits
STEP_SCALE_2 = 4  # AC quantization step of scale 2 (JPEG_AC_STEP_SCALE_2)
BLACK_BLOCKS_SCALE_4 = 2.7  # black blocks for each block of the screen, in the largest frame of this scale (800x600)


def coefficients(pixels):
    """DCT of all of the blocks that hold pixels x pixels of the screen (block, 64)"""
    count = pixels * pixels
    patterns = ((np.arange(1 << count)[:, None] >> np.arange(count)) & 1).reshape(-1, pixels, pixels).astype(float)
    basis = DCT @ np.kron(np.eye(pixels), np.ones((8 // pixels, 1)))
    return np.einsum('ui,pij,vj->puv', basis, patterns * LEVEL, basis).reshape(-1, 64)


def round_half_away(values):
    return (np.sign(values) * np.floor(np.abs(values) + 0.5)).astype(int)


def count_symbols(quantized):
    """Count the AC symbols of each block (block, 256)"""
    counts = np.zeros((len(quantized), 256), int)
    runs = np.zeros(len(quantized), int)
    blocks = np.arange(len(quantized))
    for i in ZIGZAG[1:]:
        values = np.abs(quantized[:, i])
        isZero = values == 0
        for block in blocks[~isZero & (runs > 15)]:
            counts[block, 0xF0] += runs[block] // 16
            runs[block] %= 16
        sizes = np.ceil(np.log2(values + 1)).astype(int)
        np.add.at(counts, (blocks[~isZero], (runs * 16 + sizes)[~isZero]), 1)
        runs = np.where(isZero, runs + 1, 0)
    counts[runs > 0, 0] += 1
    return counts


def code_lengths(weights):
    """Huffman code lengths of the symbols. The code of all ones is left unused, as JPEG requires"""
    floor = max(weights.values()) * 1e-9
    while True:
        heap = [(max(w, floor), i, [s]) for i, (s, w) in enumerate(weights.items())] + [(0, -1, [None])]
        heapq.heapify(heap)
        lengths = dict.fromkeys(list(weights) + [None], 0)
        order = len(heap)
        while len(heap) > 1:
            a, b = heapq.heappop(heap), heapq.heappop(heap)
            for symbol in a[2] + b[2]:
                lengths[symbol] += 1
            heapq.heappush(heap, (a[0] + b[0], order, a[2] + b[2]))
            order += 1
        del lengths[None]
        if max(lengths.values()) <= MAX_CODE_LENGTH:
            return lengths
        floor *= 2


def fit_ac(counts, symbols, blackBlocks):
    """Code lengths that make the longest block, and blackBlocks times a block without AC, as short as possible"""
    extraBits = np.arange(256) & 15
    weights = np.full(len(counts), 1 / len(counts))
    top = max(1, len(counts) // 300)
    best = None
    for _ in range(80):
        totals = weights @ counts
        totals[0] += blackBlocks
        lengths = code_lengths({s: totals[s] for s in symbols})
        costs = counts @ (np.array([lengths.get(s, 0) for s in range(256)]) + extraBits)
        total = costs.max() + blackBlocks * lengths[0]
        if best is None or total < best[0]:
            best = (total, costs.max(), lengths)
        weights *= 0.9
        weights[np.argsort(-costs, kind='stable')[:top]] += 0.1 / top
    return best[1:]


def print_array(kind, name, values, comment):
    print(f'\n// {comment}\nstatic const {kind} {name}[] = {{')
    for i in range(0, len(values), 16):
        print('  ' + ' '.join(f'{v},' for v in values[i:i + 16]))
    print('};')


def print_huffman(name, lengths, comment):
    symbols = sorted(lengths, key=lambda s: (lengths[s], s))
    counts = [sum(1 for s in symbols if lengths[s] == n) for n in range(1, MAX_CODE_LENGTH + 1)]
    print_array('uint8_t', name, counts + symbols, comment + ': the number of codes of each length, then the symbols')


def main():
    allSymbols = [0x00, 0xF0] + [run << 4 | size for run in range(16) for size in range(1, 11)]

    # Scale 4: divide each frequency by what one pixel adds to it, so that every value is a small integer
    blocks4 = coefficients(2)
    onePixel = np.abs(blocks4[1])
    multiples = np.maximum(1, np.ceil(onePixel / 255))
    steps4 = np.maximum(1, np.where(onePixel < 0.5, 1, round_half_away(onePixel / multiples)))
    counts4 = count_symbols(round_half_away(blocks4 / steps4))
    worst4, ac4 = fit_ac(counts4, [s for s in allSymbols if counts4[:, s].any() or s == 0],
                         BLACK_BLOCKS_SCALE_4)

    # Scale 2: the same step for all frequencies
    worst2, ac2 = fit_ac(count_symbols(round_half_away(coefficients(4) / STEP_SCALE_2)), allSymbols, 0)

    print('// Tables of the JPEG encoder. Generated by tools/jpeg_tables.py. Do not edit\n\n#pragma once\n\n#include <stdint.h>')
    print_array('uint8_t', 'JPEG_AC_STEPS_SCALE_4', [int(v) for v in steps4],
                f'Scale 4: AC quantization steps at the maximum brightness (row by row). A block has up to {worst4} bits of AC')
    print_huffman('JPEG_AC_CODES_SCALE_4', ac4, 'Scale 4: AC Huffman table')
    print(f'\n// Scale 2: AC quantization step. A block has up to {worst2} bits of AC')
    print(f'static const int JPEG_AC_STEP_SCALE_2 = {STEP_SCALE_2};')
    print_huffman('JPEG_AC_CODES_SCALE_2', ac2, 'Scale 2: AC Huffman table')


if __name__ == '__main__':
    main()
