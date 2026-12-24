import {defineConfig} from 'vite'
import {svelte} from '@sveltejs/vite-plugin-svelte'
import tailwindcss from '@tailwindcss/vite'
import path from 'node:path'
import {viteSingleFile} from 'vite-plugin-singlefile'

const root = import.meta.dirname
export default defineConfig({
    root,
    base: './',
    plugins: [svelte({configFile: path.resolve(root, '../svelte.config.js')}), tailwindcss(), viteSingleFile()],
    resolve: {
        alias: {
            '$lib/api': path.join(root, 'bridge.ts'),
            '$lib': path.resolve(root, '../src/lib'),
        },
    },
    server: {
        fs: {allow: [path.resolve(root, '..'), path.resolve(root, '../../simulator/esp_qrcode')]},
        // VITE_BOARD=http://matrixcontroller.local shows that board's live view next to the simulator.
        // Nothing but the picture is passed on: the simulator can't change the board
        proxy: process.env.VITE_BOARD ? {'/api/system/panel': process.env.VITE_BOARD} : undefined,
    },
})
