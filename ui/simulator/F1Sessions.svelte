<script lang="ts" module>
    import {readRecording, type Recording} from './recording'

    // Kept here so that showing another app doesn't lose them
    let session = $state(0)
    let status = $state(1)
    let recording = $state.raw<Recording | null>(null)
    let position = $state<number | null>(null) // null while a sample session is shown
</script>

<script lang="ts">
    import Alert from '$lib/Alert.svelte'
    import {playRecording, selectSession} from './bridge'

    // Same order as sessions and State in simulator/F1Sessions.cpp
    const sessions = ['Race', 'Sprint', 'Practice 2', 'Qualifying Q1', 'Qualifying Q2', 'Qualifying Q3',
        'Sprint qualifying SQ1', 'Sprint qualifying SQ2', 'Sprint qualifying SQ3', 'Testing']
    const statuses = ['Before the start', 'Running', 'Suspended', 'MultiViewer paused', 'Finished', 'Closed',
        'No live session']

    let input: HTMLInputElement
    let loading = $state(false)
    let error = $state('')

    function showSample() {
        position = null
        selectSession(session, status)
    }

    function play() {
        position = 0
        playRecording(recording!, ms => position = ms)
    }

    async function load() {
        const file = input.files?.[0]
        if (!file) return
        loading = true
        error = ''
        try {
            const loaded = await readRecording(file)
            if (position !== null) showSample()
            recording = loaded
        } catch (reason) {
            error = `${file.name}: ${reason instanceof Error ? reason.message : reason}`
        }
        loading = false
        input.value = '' // so that the same file can be chosen again once it is fixed
    }

    function time(ms: number) {
        const seconds = Math.floor(ms / 1000)
        return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`
    }
</script>

<div class="controls">
    <label>Sample session
        <select bind:value={session} onchange={showSample} disabled={position !== null}>
            {#each sessions as name, value}<option {value}>{name}</option>{/each}
        </select>
    </label>
    <label>Session status
        <select bind:value={status} onchange={showSample} disabled={position !== null}>
            {#each statuses as name, value}<option {value}>{name}</option>{/each}
        </select>
    </label>
</div>
<div class="controls">
    <button onclick={() => input.click()} disabled={loading}>{loading ? 'Reading…' : 'Open recording'}</button>
    <input bind:this={input} onchange={load} type="file" accept=".jsonl,.json" aria-label="F1 recording" hidden/>
    {#if recording}
        <button onclick={play}>{position === null ? 'Play' : 'Replay'}</button>
        {#if position !== null}<button onclick={showSample}>Back to samples</button>{/if}
        <span class="file">{recording.name}</span>
        <output aria-label="Recording position">
            {time(position ?? 0)} / {time(recording.duration)}{position === recording.duration ? ' · Ended' : ''}
        </output>
    {/if}
</div>
{#if error}
    <div class="controls"><Alert title="Couldn't open the recording" message={error}/></div>
{/if}

<style>
    /* Same look as the controls in Simulator.svelte */
    .controls, label { display:flex; align-items:center; gap:12px; flex-wrap:wrap; }
    .controls { margin-top:14px; font-size:14px; }
    button, select { background:#25262a; padding:9px 14px; border-radius:10px; cursor:pointer; }
    button:hover, select:hover { background:#36383d; }
    :disabled { opacity:.5; pointer-events:none; }
    .file { overflow-wrap:anywhere; color:#a0a3ad; }
    output { font-variant-numeric:tabular-nums; }
</style>
