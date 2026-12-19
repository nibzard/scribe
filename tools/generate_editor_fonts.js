#!/usr/bin/env node
/*
 * Generate the fonts of the editor and of the user interface.
 *
 *   node tools/generate_editor_fonts.js        (also: tools/generate_editor_fonts.ps1)
 *
 * The script needs Node.js and npm. It downloads the font converter lv_font_conv from the npm
 * registry into a temporary directory. It writes these files to
 * components/scribe_ui/theme/generated:
 *
 *   scribe_font_<family>_<size>.c          The characters of ASCII. The editor uses them.
 *   scribe_font_<family>_<size>_latin.c    The other characters that a document can have, in
 *                                          the same family and size: the letters of the languages
 *                                          that use the Latin alphabet, and common punctuation.
 *   scribe_fonts.h, scribe_fonts_manifest.c
 *
 * The Latin fonts contain these characters:
 *   - Latin-1 Supplement and Latin Extended-A,
 *   - each character that the keyboard layouts can type (components/scribe_input/keymap.cpp),
 *   - common punctuation, and the characters without a width.
 *
 * The bitmaps of the Latin fonts are compressed. The firmware needs
 * CONFIG_LV_USE_FONT_COMPRESSED for them. DejaVu Sans has each of these characters.
 * fonts.cpp sets it as the last fallback of the other families.
 *
 * A font file has the options of its generation in the comment at the start. The script writes
 * the new files to a temporary directory. It replaces the old files only when each conversion
 * succeeded.
 */
'use strict';

const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const root = path.resolve(__dirname, '..');
const fontsDir = path.join(root, 'assets', 'fonts');
const outDir = path.join(root, 'components', 'scribe_ui', 'theme', 'generated');

// A new version of the converter can change each bitmap. Change the version with care.
const toolVersion = '1.5.3';
const toolDir = path.join(os.tmpdir(), 'scribe-lv_font_conv-' + toolVersion);

// Sizes of the editor fonts. Theme::getEditorFont() picks the nearest size.
const editorSizes = [14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 56, 64, 72];

const asciiRange = '0x20-0x7F';

// Latin-1 Supplement and Latin Extended-A: the letters of the languages that use the Latin
// alphabet, with their capitals.
const latinBlocks = [[0xa0, 0xff], [0x100, 0x17f]];

// The file of the keyboard layouts. Each layout puts a character that a key types in a string
// literal, with "\xHH" escapes for the bytes of UTF-8.
const keymapFile = path.join(root, 'components', 'scribe_input', 'keymap.cpp');

// fonts.cpp sets the Latin fonts of this family as the last fallback of the other families,
// because their font files lack a few characters.
const fallbackFamilyId = 'dejavu';

// Characters that a document from a computer often has: hyphens, dashes, quotation marks,
// dagger, bullet, ellipsis, per mille, primes, guillemets, euro, trademark, minus.
const punctuation = [
    0x2010, 0x2011, 0x2013, 0x2014, 0x2015,
    0x2018, 0x2019, 0x201a, 0x201b,
    0x201c, 0x201d, 0x201e, 0x201f,
    0x2020, 0x2021, 0x2022, 0x2026,
    0x2030, 0x2032, 0x2033, 0x2039, 0x203a,
    0x20ac, 0x2122, 0x2212,
];

// Characters without a width. LVGL shows a box for a character that the font does not have.
const zeroWidth = [0x200b, 0x200c, 0x200d, 0x2060, 0xfeff];

function sortedUnion(a, b) {
    return [...new Set([...a, ...b])].sort((x, y) => x - y);
}

// Returns the bytes of each string literal of a C++ file. The script skips the comments and the
// characters in quotes, and it decodes the escapes of C: "\xHH", octal numbers, "\n", "\t",
// "\r".
function stringLiterals(text) {
    const literals = [];
    let i = 0;
    while (i < text.length) {
        const c = text[i];
        if (c === '/' && text[i + 1] === '/') {
            const end = text.indexOf('\n', i);
            i = end < 0 ? text.length : end;
        } else if (c === '/' && text[i + 1] === '*') {
            const end = text.indexOf('*/', i + 2);
            i = end < 0 ? text.length : end + 2;
        } else if (c === '"') {
            i += 1;
            const bytes = [];
            while (i < text.length && text[i] !== '"') {
                if (text[i] === '\\' && i + 1 < text.length) {
                    i += 1;
                    const e = text[i];
                    if (e === 'x') {
                        i += 1;
                        let h = '';
                        while (i < text.length && h.length < 2 && /[0-9a-fA-F]/.test(text[i])) {
                            h += text[i];
                            i += 1;
                        }
                        bytes.push(h ? parseInt(h, 16) & 0xff : 0);
                        continue;
                    }
                    if (e >= '0' && e <= '7') {
                        let o = '';
                        while (i < text.length && o.length < 3 && /[0-7]/.test(text[i])) {
                            o += text[i];
                            i += 1;
                        }
                        bytes.push(parseInt(o, 8) & 0xff);
                        continue;
                    }
                    bytes.push(...Buffer.from({ n: '\n', t: '\t', r: '\r' }[e] || e, 'utf8'));
                    i += 1;
                    continue;
                }
                bytes.push(...Buffer.from(text[i], 'utf8'));
                i += 1;
            }
            i += 1;
            literals.push(Buffer.from(bytes));
        } else if (c === "'") {
            i += 1;
            while (i < text.length && text[i] !== "'") {
                i += text[i] === '\\' ? 2 : 1;
            }
            i += 1;
        } else {
            i += 1;
        }
    }
    return literals;
}

// Returns the code points outside ASCII that the keyboard layouts can type. A character that the
// fonts do not have is a box on the display.
function typedCodePoints() {
    const points = new Set();
    const decoder = new TextDecoder('utf-8', { fatal: true });
    for (const bytes of stringLiterals(fs.readFileSync(keymapFile, 'utf8'))) {
        let text;
        try {
            text = decoder.decode(bytes);
        } catch (error) {
            throw new Error(keymapFile + ' has a string literal that is not valid UTF-8: ' + bytes.toString('hex'));
        }
        for (const ch of text) {
            if (ch.codePointAt(0) > 0x7e) {
                points.add(ch.codePointAt(0));
            }
        }
    }
    if (points.size === 0) {
        throw new Error(keymapFile + ' puts no character outside ASCII in a string literal');
    }
    return [...points].sort((a, b) => a - b);
}

// Returns the sizes of the fonts that LVGL builds in and that sdkconfig.defaults enables
// (CONFIG_LV_FONT_MONTSERRAT_<size>). Theme::getUIFont() picks the nearest of these sizes, and
// the user interface uses the family "montserrat".
function builtinUiSizes() {
    const text = fs.readFileSync(path.join(root, 'sdkconfig.defaults'), 'utf8');
    const sizes = [...text.matchAll(/^CONFIG_LV_FONT_MONTSERRAT_(\d+)=y\s*$/gm)].map((m) => Number(m[1]));
    if (sizes.length === 0) {
        throw new Error('sdkconfig.defaults enables no font of LVGL (CONFIG_LV_FONT_MONTSERRAT_<size>)');
    }
    return sizes.sort((x, y) => x - y);
}

// Returns the set of code points that the font file has a glyph for.
function glyphCodePoints(file) {
    const buf = fs.readFileSync(file);
    const numTables = buf.readUInt16BE(4);
    let cmap = -1;
    for (let i = 0; i < numTables; i += 1) {
        const record = 12 + i * 16;
        if (buf.toString('latin1', record, record + 4) === 'cmap') {
            cmap = buf.readUInt32BE(record + 8);
        }
    }
    if (cmap < 0) {
        throw new Error(file + ' has no cmap table');
    }
    const points = new Set();
    // Each encoding record has the platform, the encoding, and the offset of its table.
    const numRecords = buf.readUInt16BE(cmap + 2);
    for (let i = 0; i < numRecords; i += 1) {
        const table = cmap + buf.readUInt32BE(cmap + 4 + i * 8 + 4);
        const format = buf.readUInt16BE(table);
        if (format === 4) {
            const segCount = buf.readUInt16BE(table + 6) / 2;
            const endOfEndCode = table + 14;
            const startCode = endOfEndCode + segCount * 2 + 2;
            const idDelta = startCode + segCount * 2;
            const idRangeOffset = idDelta + segCount * 2;
            for (let seg = 0; seg < segCount; seg += 1) {
                const end = buf.readUInt16BE(endOfEndCode + seg * 2);
                const start = buf.readUInt16BE(startCode + seg * 2);
                const delta = buf.readUInt16BE(idDelta + seg * 2);
                const rangeOffset = buf.readUInt16BE(idRangeOffset + seg * 2);
                for (let cp = start; cp <= end && cp !== 0xffff; cp += 1) {
                    if (rangeOffset === 0) {
                        if (((cp + delta) & 0xffff) !== 0) {
                            points.add(cp);
                        }
                    } else if (buf.readUInt16BE(idRangeOffset + seg * 2 + rangeOffset + (cp - start) * 2) !== 0) {
                        points.add(cp);
                    }
                }
            }
        } else if (format === 12) {
            const numGroups = buf.readUInt32BE(table + 12);
            for (let g = 0; g < numGroups; g += 1) {
                const group = table + 16 + g * 12;
                const start = buf.readUInt32BE(group);
                const end = buf.readUInt32BE(group + 4);
                if (buf.readUInt32BE(group + 8) !== 0) {
                    for (let cp = start; cp <= end; cp += 1) {
                        points.add(cp);
                    }
                }
            }
        }
    }
    return points;
}

// Returns the ranges in the format of the option -r, for example "0xA0-0xFF,0x2013-0x2015".
function formatRanges(points) {
    const sorted = [...points].sort((a, b) => a - b);
    const parts = [];
    for (let i = 0; i < sorted.length;) {
        let j = i;
        while (j + 1 < sorted.length && sorted[j + 1] === sorted[j] + 1) {
            j += 1;
        }
        const hex = (cp) => '0x' + cp.toString(16).toUpperCase();
        parts.push(i === j ? hex(sorted[i]) : hex(sorted[i]) + '-' + hex(sorted[j]));
        i = j + 1;
    }
    return parts.join(',');
}

// Puts the converter in a temporary directory. The script does not need a global install.
function installTool() {
    const entry = path.join(toolDir, 'node_modules', 'lv_font_conv', 'lv_font_conv.js');
    if (!fs.existsSync(entry)) {
        fs.mkdirSync(toolDir, { recursive: true });
        const command = 'npm install --prefix "' + toolDir + '" --no-audit --no-fund lv_font_conv@' + toolVersion;
        const result = spawnSync(command, { shell: true, stdio: ['ignore', 'ignore', 'inherit'] });
        if (result.status !== 0) {
            throw new Error('npm could not install lv_font_conv: ' + command);
        }
    }
    return entry;
}

// The directory of the generated files, relative to the root of the repository.
const relativeOutDir = 'components/scribe_ui/theme/generated';

// Returns true for a file that this script writes.
function isGeneratedFile(name) {
    return /^scribe_font_.*\.c$/.test(name) || /^scribe_fonts.*\.h$/.test(name) ||
        name === 'scribe_fonts_manifest.c';
}

// Converts one font into relativeOutDir of workDir. The paths in the comment at the start of the
// file are relative, so that the files are the same on each computer.
function convert(entry, workDir, familyId, size, ranges, name, plain) {
    const args = [entry, '--size', String(size), '--bpp', '4', '--format', 'lvgl'];
    if (plain) {
        args.push('--no-compress');
    }
    args.push('--lv-include', 'lvgl.h', '--font', 'assets/fonts/' + familyId + '.ttf', '-r', ranges,
        '--force-fast-kern-format', '--lv-font-name', name,
        '-o', relativeOutDir + '/' + name + '.c');
    const result = spawnSync(process.execPath, args, { cwd: workDir, stdio: ['ignore', 'ignore', 'inherit'] });
    if (result.status !== 0) {
        throw new Error('lv_font_conv failed for ' + name);
    }
}

function main() {
    const entry = installTool();
    const uiSizes = builtinUiSizes();
    const families = [
        { id: 'montserrat', latinSizes: sortedUnion(editorSizes, uiSizes) },
        { id: 'dejavu', latinSizes: editorSizes },
        { id: 'ubuntu', latinSizes: editorSizes },
    ];

    const typed = typedCodePoints();
    const latinBlocksPoints = latinBlocks.flatMap(([lo, hi]) => {
        const points = [];
        for (let cp = lo; cp <= hi; cp += 1) {
            points.push(cp);
        }
        return points;
    });
    const wanted = sortedUnion([...latinBlocksPoints, ...typed, ...punctuation, ...zeroWidth], []);
    const typedOutsideBlocks = typed.filter((cp) => !latinBlocksPoints.includes(cp));
    console.log('The keyboard layouts type ' + typed.length + ' characters outside ASCII, ' +
        typedOutsideBlocks.length + ' of them outside the Latin blocks: ' + formatRanges(typedOutsideBlocks));

    // The script writes the new files to a temporary directory. It replaces the old files only
    // when each conversion succeeded.
    const workDir = fs.mkdtempSync(path.join(os.tmpdir(), 'scribe-fonts-'));
    try {
        const workFonts = path.join(workDir, 'assets', 'fonts');
        const workOut = path.join(workDir, relativeOutDir);
        fs.mkdirSync(workFonts, { recursive: true });
        fs.mkdirSync(workOut, { recursive: true });

        const header = ['#pragma once', '#include <lvgl.h>', '#include <stddef.h>', '',
            '#ifdef __cplusplus', 'extern "C" {', '#endif', '',
            'typedef struct {', '    int size_px;', '    const lv_font_t* font;', '} ScribeFontEntry;', ''];
        const manifest = ['#include "scribe_fonts.h"', ''];

        for (const family of families) {
            const ttfName = family.id + '.ttf';
            const glyphs = glyphCodePoints(path.join(fontsDir, ttfName));
            const latinPoints = wanted.filter((cp) => glyphs.has(cp));
            const latinRanges = formatRanges(latinPoints);
            if (family.id === fallbackFamilyId) {
                // The other families use the fonts of this family for the characters that they lack.
                const missing = typed.filter((cp) => !glyphs.has(cp));
                if (missing.length > 0) {
                    throw new Error(ttfName + ' lacks characters of the keyboard layouts: ' +
                        formatRanges(missing));
                }
            }
            fs.copyFileSync(path.join(fontsDir, ttfName), path.join(workFonts, ttfName));

            for (const size of editorSizes) {
                const name = 'scribe_font_' + family.id + '_' + size;
                header.push('extern const lv_font_t ' + name + ';');
                convert(entry, workDir, family.id, size, asciiRange, name, true);
            }
            header.push('', 'extern const ScribeFontEntry scribe_' + family.id + '_fonts[];',
                'extern const size_t scribe_' + family.id + '_font_count;', '');
            manifest.push('const ScribeFontEntry scribe_' + family.id + '_fonts[] = {');
            for (const size of editorSizes) {
                manifest.push('    { ' + size + ', &scribe_font_' + family.id + '_' + size + ' },');
            }
            manifest.push('};',
                'const size_t scribe_' + family.id + '_font_count = ' +
                'sizeof(scribe_' + family.id + '_fonts) / sizeof(scribe_' + family.id + '_fonts[0]);', '');

            for (const size of family.latinSizes) {
                const name = 'scribe_font_' + family.id + '_' + size + '_latin';
                header.push('extern const lv_font_t ' + name + ';');
                convert(entry, workDir, family.id, size, latinRanges, name, false);
            }
            header.push('', 'extern const ScribeFontEntry scribe_' + family.id + '_latin_fonts[];',
                'extern const size_t scribe_' + family.id + '_latin_font_count;', '');
            manifest.push('const ScribeFontEntry scribe_' + family.id + '_latin_fonts[] = {');
            for (const size of family.latinSizes) {
                manifest.push('    { ' + size + ', &scribe_font_' + family.id + '_' + size + '_latin },');
            }
            manifest.push('};',
                'const size_t scribe_' + family.id + '_latin_font_count = ' +
                'sizeof(scribe_' + family.id + '_latin_fonts) / sizeof(scribe_' + family.id + '_latin_fonts[0]);', '');

            console.log(family.id + ': ' + latinPoints.length + ' Latin characters in ' +
                family.latinSizes.length + ' sizes' +
                (latinPoints.length < wanted.length ? ' (the font file lacks ' +
                    formatRanges(wanted.filter((cp) => !latinPoints.includes(cp))) + ')' : ''));
        }

        header.push('#ifdef __cplusplus', '}', '#endif');
        fs.writeFileSync(path.join(workOut, 'scribe_fonts.h'), header.join('\n') + '\n');
        fs.writeFileSync(path.join(workOut, 'scribe_fonts_manifest.c'), manifest.join('\n') + '\n');

        // Each conversion succeeded. Replace the old files.
        fs.mkdirSync(outDir, { recursive: true });
        for (const name of fs.readdirSync(outDir)) {
            if (isGeneratedFile(name)) {
                fs.unlinkSync(path.join(outDir, name));
            }
        }
        for (const name of fs.readdirSync(workOut)) {
            fs.copyFileSync(path.join(workOut, name), path.join(outDir, name));
        }
    } finally {
        fs.rmSync(workDir, { recursive: true, force: true });
    }
    console.log('Generated fonts in ' + outDir);
}

if (require.main === module) {
    try {
        main();
    } catch (error) {
        console.error(error.message);
        process.exit(1);
    }
} else {
    module.exports = { builtinUiSizes, glyphCodePoints, formatRanges, stringLiterals, typedCodePoints };
}
