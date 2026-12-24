<script lang="ts">
    import {onMount} from 'svelte'
    import Apps from '$lib/Apps.svelte'
    import {active, screen} from './bridge'
    import Faults from './Faults.svelte'
    import BrowserStats from './BrowserStats.svelte'
    import {measured} from './stats.svelte'
    import PanelMirror from '$lib/PanelMirror.svelte'

    let canvas: HTMLCanvasElement
    let paused = $state(false)
    let speed = $state(1)
    let flipped = $state(false)
    let brightness = $state(100)
    let weather = $state(0)
    let flag = $state(1)
    let closed = $state(false)
    let replay = $state(false)
    let recorder = $state<MediaRecorder | null>(null)
    const flags = [[1, 'Green'], [2, 'Yellow'], [4, 'Safety car'], [5, 'Red'], [6, 'Virtual safety car'], [7, 'VSC ending']] as const
    const sequence = [1, 2, 4, 1, 6, 7, 1, 5]
    let replayStart = 0
    let elapsed = 0

    onMount(() => {
        const draw = measured(screen(canvas))
        const start = Date.now()
        let last = performance.now()
        let id: number
        function tick(now: number) {
            if (!paused) elapsed += Math.max(0, now - last) * speed
            last = now
            const step = Math.floor((elapsed - replayStart) / 12000) % sequence.length
            draw(elapsed, start + elapsed, weather, replay ? sequence[step] : flag, closed, flipped, brightness)
            id = requestAnimationFrame(tick)
        }
        tick(last)
        return () => cancelAnimationFrame(id)
    })

    function download(url: string, name: string) {
        const a = document.createElement('a')
        a.href = url
        a.download = 'matrix-' + name
        a.click()
    }

    function record() {
        if (recorder) {
            recorder.stop()
            recorder = null
            return
        }
        const stream = canvas.captureStream(30)
        const video = new MediaRecorder(stream)
        const chunks: Blob[] = []
        video.ondataavailable = event => chunks.push(event.data)
        video.onstop = () => {
            stream.getTracks().forEach(track => track.stop())
            const url = URL.createObjectURL(new Blob(chunks, {type: video.mimeType}))
            download(url, video.mimeType.includes('mp4') ? 'clip.mp4' : 'clip.webm')
            setTimeout(() => URL.revokeObjectURL(url), 10000)
        }
        video.start()
        recorder = video
    }
</script>

<main>
    <section>
        <header>
            <h1>Matrix Controller</h1>
            <span>Simulator</span>
        </header>
        <div class="panel">
            <canvas bind:this={canvas} aria-label="Virtual LED matrix"></canvas>
        </div>
        <div class="controls">
            <button onclick={() => paused = !paused}>{paused ? 'Resume' : 'Pause'}</button>
            <select aria-label="Playback speed" bind:value={speed}>
                {#each [0.25, 1, 2, 5, 10] as rate}<option value={rate}>{rate}×</option>{/each}
            </select>
            <button aria-pressed={flipped} onclick={() => flipped = !flipped}>Flip</button>
            <label>Brightness <input type="range" min="5" max="100" bind:value={brightness}/></label>
        </div>
        <div class="controls">
            <button onclick={() => canvas.requestFullscreen()}>Fullscreen</button>
            <button onclick={() => download(canvas.toDataURL(), 'frame.png')}>Save PNG</button>
            {#if typeof MediaRecorder !== 'undefined'}
                <button aria-pressed={!!recorder} onclick={record}>{recorder ? 'Stop & save' : 'Record'}</button>
            {/if}
        </div>
        {#if $active === 'weather'}
            <div class="controls">
                <label>Sample weather
                    <select bind:value={weather}>
                        <option value={0}>Clear</option><option value={3}>Cloudy</option>
                        <option value={61}>Rain</option><option value={71}>Snow</option><option value={95}>Storm</option>
                    </select>
                </label>
            </div>
        {:else if $active === 'f1'}
            <div class="controls">
                <label>Sample race
                    <select bind:value={flag} disabled={replay}>
                        {#each flags as [value, name]}<option {value}>{name}</option>{/each}
                    </select>
                </label>
                <button aria-pressed={replay} onclick={() => { replayStart = elapsed; replay = !replay }}>Cycle flags</button>
                <label><input type="checkbox" bind:checked={closed}/> Pit lane closed</label>
            </div>
        {/if}
        <Faults/>
        <BrowserStats/>
        <p>128 × 64 LEDs · Browser time · Settings saved on this device</p>
        <!-- Only on the development server with a board address (see vite.config.ts): the built file never uses the network -->
        {#if import.meta.env.DEV && import.meta.env.VITE_BOARD}<PanelMirror title="Real panel at {import.meta.env.VITE_BOARD}"/>{/if}
    </section>
    <aside><Apps config={null}/></aside>
</main>

<style>
    main { display:grid; grid-template-columns:minmax(0, 1fr) minmax(320px, 32%); gap:4vw; max-width:1600px; margin:auto; padding:5vh 4vw; }
    section { position:sticky; top:5vh; align-self:start; min-width:0; }
    header, .controls, label { display:flex; align-items:center; gap:12px; flex-wrap:wrap; }
    h1 { font-size:clamp(22px, 3vw, 32px); font-weight:700; letter-spacing:-.04em; }
    span { color:#75e8b8; background:#11342a; border-radius:20px; font-size:13px; padding:4px 12px; }
    .panel { margin:24px 0; padding:1.8%; background:#08090b; border:1px solid #33363b; border-radius:16px; box-shadow:0 14px 40px #0006; }
    canvas { display:block; width:100%; aspect-ratio:2; object-fit:contain; }
    canvas:fullscreen { background:black; height:100%; }
    .controls { margin-top:14px; font-size:14px; }
    .controls button, select { background:#25262a; padding:9px 14px; border-radius:10px; cursor:pointer; }
    .controls button:hover, select:hover { background:#36383d; }
    .controls button[aria-pressed=true] { color:#75e8b8; background:#11342a; }
    input { accent-color:#75e8b8; }
    p { font-size:13px; margin:24px 0; color:#a0a3ad; }
    @media(max-width:850px) {
        main { grid-template-columns:100%; gap:12px; padding:20px 5vw; }
        section { position:static; }
    }
</style>
