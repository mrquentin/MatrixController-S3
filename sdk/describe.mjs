// Asks a compiled app what it is: its id, name, settings and their defaults. For build.py, which puts it
// into the package. Prints it as JSON, along with what's wrong with the app, if anything.
import {readFileSync} from 'node:fs'

const module = new WebAssembly.Module(readFileSync(process.argv[2]))
let result = ''
const text = (pointer, length) => new TextDecoder().decode(new Uint8Array(app.memory.buffer, pointer, length))
const offered = {
    log: () => {}, result: (pointer, length) => { result = text(pointer, length) },
    fill: () => {}, set_pixel: () => {}, fill_rect: () => {}, draw_line: () => {}, draw_circle: () => {},
    fill_circle: () => {}, draw_text: () => {}, width: () => 128, height: () => 64,
    millis: () => 0, epoch_ms: () => 0n, local_time: () => {}, to_epoch: () => 0n, http_request: () => 1,
    json_field: () => 0, json_element: () => 0, json_first: () => 0, json_next: () => 0, json_text: () => -1,
    json_key: () => -1, json_integer: () => 0n, json_number: () => 0, json_boolean: () => 0, json_compare: () => 0,
}
const unknown = WebAssembly.Module.imports(module).filter(({module, name}) => module !== 'matrix' || !(name in offered))
if (unknown.length) {
    console.error(`The app uses what the controller doesn't offer: ${unknown.map(({module, name}) => `${module}.${name}`).join(', ')}.
Files, time() and mktime(), printf() and threads don't exist there. See sdk/include/matrix/ for what does.`)
    process.exit(1)
}
const app = new WebAssembly.Instance(module, {matrix: offered}).exports
app._initialize()
app.app_describe()
console.log(result)
