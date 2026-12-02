// Web Config coordinate formats: every display format must read back as the same coordinate.
//
// Loads convertInput() and identifyInputType() from AP-Config/src/main.js (no browser or unit needed),
// formats coordinates in each format and parses the result.
//
//   node webconfig_coordinates_test.js [path/to/main.js]

const fs = require('fs');
const path = require('path');

const mainJs = process.argv[2] || path.join(__dirname, '..', '..', 'RTK_Everywhere', 'AP-Config', 'src', 'main.js');
const src = fs.readFileSync(mainJs, 'utf8');

function functionText(name) {
    const start = src.indexOf('function ' + name + '(');
    if (start < 0) throw new Error('main.js has no function ' + name);
    let depth = 0;
    for (let i = src.indexOf('{', start); i < src.length; i++) {
        if (src[i] == '{') depth++;
        else if (src[i] == '}' && --depth == 0) return src.slice(start, i + 1);
    }
    throw new Error('unterminated function ' + name);
}

const types = src.match(/const CoordinateTypes = \{[\s\S]*?\}/)[0];
const code = types + ';\nvar convertedCoordinate = 0.0;\n' +
    ['identifyInputType', 'convertInput', 'isdigit', 'setCharAt'].map(functionText).join('\n') +
    '\nreturn { CoordinateTypes, identifyInputType, convertInput, converted: () => convertedCoordinate };';
const lib = new Function(code)();
const T = lib.CoordinateTypes;

// The firmware's CoordinateInputType (settings.h): Web Config receives coordinateInputType as this number
const firmwareOrder = ['DD', 'DDMM', 'DDDMM', 'DD_MM', 'DD_MM_DASH', 'DD_MM_SYMBOL', 'DDMMSS', 'DD_MM_SS',
    'DD_MM_SS_DASH', 'DD_MM_SS_SYMBOL', 'DDMMSS_NO_DECIMAL', 'DD_MM_SS_NO_DECIMAL', 'DD_MM_SS_DASH_NO_DECIMAL',
    'INVALID_UNKNOWN'];

let failures = 0;
function fail(message) {
    failures++;
    console.log('FAIL ' + message);
}

firmwareOrder.forEach((name, value) => {
    if (T['COORDINATE_INPUT_TYPE_' + name] !== value)
        fail(`CoordinateTypes.${name} is ${T['COORDINATE_INPUT_TYPE_' + name]}, firmware uses ${value}`);
});

// Both hemispheres, three digit longitudes, values between -1 and 0, and values that round up to 60 seconds
const coordinates = [40.0901, 40.0833333, 40.083333333333, -105.1849, -0.1276, 0.5, -0.0001, 51.5007, 40.00027,
    -105.0002, 89.99999999, -179.9999999, 0];
let count = 0;
for (const name of firmwareOrder.slice(0, -1)) {
    const type = T['COORDINATE_INPUT_TYPE_' + name];
    const tolerance = name.endsWith('NO_DECIMAL') ? 0.5 / 3600 : 1e-6;
    for (const c of coordinates) {
        const text = lib.convertInput(c, type);
        const found = lib.identifyInputType(String(text));
        const back = Number(lib.converted());
        count++;
        if (found == T.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN || !(Math.abs(back - c) <= tolerance))
            fail(`${name} ${c} -> "${text}" -> ${found == T.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN ? 'invalid' : back}`);
    }
}

// Entries a user may type
const entries = [
    ['40°05\'25.207544"', 40.090335429], ['40° 05\' 25.207544"', 40.090335429], ['-105°11.0864832\'', -105.18477472],
    ['-0 07.656', -0.1276], ['40 05 25.207544', 40.090335429], ['4005.4201257', 40.090335428],
];
for (const [text, value] of entries) {
    const found = lib.identifyInputType(text);
    count++;
    if (found == T.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN || Math.abs(Number(lib.converted()) - value) > 1e-8)
        fail(`entry "${text}" -> ${found == T.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN ? 'invalid' : lib.converted()}`);
}
for (const text of ['40 75.0', '40 05 60', '40.09.03', '40x05', '40.0901"', "-105-11.08'"]) {
    count++;
    if (lib.identifyInputType(text) != T.COORDINATE_INPUT_TYPE_INVALID_UNKNOWN)
        fail(`entry "${text}" should be refused`);
}

console.log(`${count - failures} of ${count} passed`);
process.exit(failures ? 1 : 0);
