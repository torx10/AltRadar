// Export the PoE2 tables AltRadar's generators read, as CSV in repoe-fork/dat-export's layout
// (rownum first; an unnamed column is "<type>_<byte offset>", "[<type>]_<offset>" for a list).
//
//   cd scripts && npm ci
//   node export_game_data.mjs <patch version, e.g. 1.0.0.2 | game install folder> <out dir>
//
// A version downloads from the game's patch server (cached in <out dir>/.cache); a folder reads its
// Bundles2. The layout comes from poe-tool-dev/dat-schema's latest release.
import { FileLoader, toCdnUrl } from 'pathofexile-dat/bundles.js';
import { readDatFile, readColumn, getHeaderLength } from 'pathofexile-dat/dat.js';
import { SCHEMA_URL, SCHEMA_VERSION, ValidFor } from 'pathofexile-dat-schema';
import * as fs from 'node:fs/promises';
import * as path from 'node:path';

const TABLES = ['Quest', 'QuestStates', 'QuestFlags', 'WorldAreas', 'NPCs', 'MapPins',
    'PassiveSkillQuestStaticRewards', 'PassiveSkills', 'Stats', 'Expedition2Runes', 'Expedition2Recipes', 'BaseItemTypes'];
const [source, outDir] = process.argv.slice(2);
if (!source || !outDir) {
    console.error('usage: node export_game_data.mjs <patch version | game folder> <out dir>');
    process.exit(2);
}

const isVersion = /^\d+(\.\d+)+$/.test(source);
const cacheDir = path.join(outDir, '.cache', isVersion ? source : 'local');
const bundles = {
    async fetchFile(name) {
        if (!isVersion) return new Uint8Array(await fs.readFile(path.join(source, 'Bundles2', name)));
        const cached = path.join(cacheDir, name.replaceAll('/', '@'));  // pathofexile-dat's own cache layout
        try {
            return new Uint8Array(await fs.readFile(cached));
        } catch {
            const response = await fetch(toCdnUrl(source, name));
            if (!response.ok) throw new Error(`${name}: HTTP ${response.status} from the patch server`);
            const bytes = new Uint8Array(await response.arrayBuffer());
            await fs.mkdir(cacheDir, { recursive: true });
            await fs.writeFile(cached, bytes);
            return bytes;
        }
    },
};

const INTEGER = { u16: [true, 2], u32: [true, 4], i16: [false, 2], i32: [false, 4], enumrow: [false, 4] };

function headersOf(table, datFile) {
    const headers = [];
    let offset = 0;
    for (const c of table.columns) {
        const [unsigned, size] = INTEGER[c.type] ?? [];
        const header = {
            name: c.name || (c.array ? `[${c.type}]_${offset}` : `${c.type}_${offset}`),
            offset,
            type: {
                array: c.array, interval: c.interval,
                integer: size ? { unsigned, size } : undefined,
                decimal: c.type === 'f32' ? { size: 4 } : undefined,
                string: c.type === 'string' ? {} : undefined,
                boolean: c.type === 'bool' ? {} : undefined,
                key: c.type === 'row' || c.type === 'foreignrow' ? { foreign: c.type === 'foreignrow' } : undefined,
            },
        };
        headers.push(header);
        offset += getHeaderLength(header, datFile);
    }
    return headers;
}

// dat-export's cell format: lists as [a,b], true as 1, false and null as empty.
const cell = v => v === null || v === undefined || v === false ? '' : v === true ? '1'
    : Array.isArray(v) ? `[${v.map(x => typeof x === 'string' ? JSON.stringify(x) : cell(x)).join(',')}]` : String(v);
const quoted = v => /[",\n\r]/.test(v) ? `"${v.replaceAll('"', '""')}"` : v;

const schema = await (await fetch(SCHEMA_URL)).json();
if (schema.version !== SCHEMA_VERSION) throw new Error('dat-schema has a format this pathofexile-dat does not read');
const loader = await FileLoader.create(bundles);
await fs.mkdir(outDir, { recursive: true });
for (const name of TABLES) {
    const table = schema.tables.find(t => t.name === name && t.validFor & ValidFor.PoE2);
    const datFile = readDatFile('.datc64', await loader.getFileContents(`Data/Balance/${name}.datc64`));
    // A list whose element type dat-schema does not know yet still takes its place in the row.
    const headers = headersOf(table, datFile).filter((h, i) => table.columns[i].type !== 'array');
    const columns = headers.map(h => readColumn(h, datFile));
    const lines = [['rownum', ...headers.map(h => h.name)].map(quoted).join(',')];
    for (let row = 0; row < datFile.rowCount; ++row)
        lines.push([String(row), ...columns.map(col => quoted(cell(col[row])))].join(','));
    await fs.writeFile(path.join(outDir, `${name}.csv`), lines.join('\n') + '\n');
    console.log(`${name}: ${datFile.rowCount} rows`);
}
