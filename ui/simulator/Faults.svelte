<script lang="ts">
    import {setFaults} from './bridge'

    // Numbered like Reply and StorageFault in simulator/
    const replies = [[0, 'OK'], [1, 'HTTP error'], [2, 'Timeout'], [3, 'Unreachable']] as const
    const weatherReplies = [...replies, [4, 'City not found'], [5, 'Forecast unavailable']] as const
    const raceReplies = [...replies, [6, 'No session']] as const

    const MAX_DELAY = 600_000

    let latency = $state<number | null>(0)
    let weather = $state(0)
    let race = $state(0)
    let storage = $state(0)
    const faulty = $derived(!!(latency || weather || race || storage))

    // Also runs before the first frame, so nothing is requested with other settings
    $effect(() => setFaults(Math.min(Math.max(0, latency ?? 0), MAX_DELAY), weather, race, storage))
</script>

<details>
    <summary>Network and storage{faulty ? ' (active)' : ''}</summary>
    <div>
        <label>Network delay (ms) <input type="number" min="0" max={MAX_DELAY} step="100" bind:value={latency}/></label>
        <label>Weather service
            <select bind:value={weather}>
                {#each weatherReplies as [value, name]}<option {value}>{name}</option>{/each}
            </select>
        </label>
        <label>MultiViewer
            <select bind:value={race}>
                {#each raceReplies as [value, name]}<option {value}>{name}</option>{/each}
            </select>
        </label>
        <label>Saving settings
            <select bind:value={storage}>
                <option value={0}>OK</option><option value={1}>Can't open the file</option>
                <option value={2}>Storage full</option>
            </select>
        </label>
    </div>
</details>

<style>
    details { margin-top:14px; font-size:14px; }
    summary { cursor:pointer; padding:9px 0; }
    div { display:grid; grid-template-columns:repeat(auto-fit, minmax(min(100%, 320px), 1fr)); gap:10px 24px; }
    label { display:flex; align-items:center; justify-content:space-between; gap:12px; }
    input, select { width:170px; background:#25262a; padding:9px 14px; border-radius:10px; }
</style>
