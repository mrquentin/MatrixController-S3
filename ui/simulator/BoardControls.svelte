<script lang="ts">
    import {chosenMode, controls, restart, status} from './board.svelte'

    let {flipped = $bindable()}: {flipped: boolean} = $props()

    function setMode(event: Event) {
        const mode = (event.currentTarget as HTMLSelectElement).value
        flipped = mode === 'upsideDown'
        if (mode === 'auto' || mode === 'upright') controls.mode = mode
    }
    const inG = (g = 0) => g.toFixed(1).replace('-', '−')
</script>

<div>
    <button onclick={restart}>Restart</button>
    <label>WiFi
        <select bind:value={controls.network}>
            <option value="joins">Joins</option>
            <option value="wrongPassword">Wrong password</option>
            <option value="notFound">Network not found</option>
        </select>
    </label>
    {#if status.stage === 'setup'}
        <label><input type="checkbox" bind:checked={controls.phone}/> Phone on setup network</label>
    {/if}
</div>
<div>
    <label>Panel hangs
        <select bind:value={controls.hang}>
            <option value="upright">Upright</option>
            <option value="upsideDown">Upside down</option>
            <option value="side">On its side</option>
            <option value="flat">Lying flat</option>
            <option value="missing">Sensor missing</option>
        </select>
    </label>
    <label>Orientation
        <select value={chosenMode(flipped)} onchange={setMode}>
            <option value="auto">Auto</option>
            <option value="upright">Upright</option>
            <option value="upsideDown">Flipped</option>
        </select>
    </label>
</div>
<p>
    {#if status.orientation.sensor}
        Accelerometer x {inG(status.orientation.x)} · y {inG(status.orientation.y)} · z {inG(status.orientation.z)} g
    {:else}
        No accelerometer found at the start
    {/if}
    · Drawn {status.orientation.upsideDown ? 'upside down' : 'upright'}
    <!-- As on the board, which has no web UI to change it in until then. Setup mode has no apps: there
         it takes another restart -->
    {#if status.stage !== 'apps' && status.orientation.mode !== chosenMode(flipped)}
        <br/>The new orientation setting applies once the apps are running
    {/if}
</p>

<style>
    div, label { display:flex; align-items:center; gap:12px; flex-wrap:wrap; }
    div { margin-top:14px; font-size:14px; }
    button, select { background:#25262a; padding:9px 14px; border-radius:10px; cursor:pointer; }
    button:hover, select:hover { background:#36383d; }
    input { accent-color:#75e8b8; }
    p { font-size:13px; margin-top:14px; color:#a0a3ad; }
</style>
