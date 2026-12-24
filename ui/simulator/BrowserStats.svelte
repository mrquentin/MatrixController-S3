<script lang="ts">
    import {formatBytes} from '$lib/format'
    import {memoryBytes} from './bridge'
    import {browser} from './stats.svelte'
</script>

<p>This browser, not a board: {browser.framesPerSecond.toFixed(0)} frames per second · {browser.renderMs.toFixed(1)} ms
    to render one · {formatBytes(memoryBytes())} of WebAssembly memory</p>

<style>
    p { font-size:13px; margin:24px 0 0; color:#a0a3ad; font-variant-numeric:tabular-nums; }
</style>
