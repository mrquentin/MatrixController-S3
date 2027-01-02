<script lang="ts">
    import {onMount, tick} from "svelte";
    import type {BoardLog, BoardReset} from "$lib/interfaces";
    import {apiRequest} from "$lib/api";
    import {requestFailure, type Failure} from "$lib/failures";
    import {ENDPOINTS} from "$lib/config";
    import {formatBytes, humanize, uptimeLabel} from "$lib/format";
    import {restartStore} from "$lib/services/restart.svelte";
    import Alert from "$lib/Alert.svelte";
    import BackButton from "$lib/BackButton.svelte";
    import PageHeader from "$lib/PageHeader.svelte";

    let { onBack }: { onBack: () => void } = $props();

    const FOLLOW_MS = 2000;
    // The board keeps 32 KB. This page can stay open for longer than that lasts
    const MAX_LOG = 200_000;

    let resets = $state<BoardReset[] | null>(null);
    let log = $state('');
    let failure = $state<Failure | null>(null);
    let box = $state<HTMLElement>();

    let boot: number | null = null;
    let end = 0;

    // Returns whether there may be more right away
    async function follow(): Promise<boolean> {
        const response = await apiRequest<BoardLog>(`${ENDPOINTS.LOG}?after=${end}`);
        failure = requestFailure(response, "Couldn't load the log");
        const part = response.data;
        if (!part) return false;
        if (part.boot !== boot) {
            const restarted = boot !== null;
            boot = part.boot;
            loadResets();
            if (restarted) {
                // The position was for the log before that
                end = 0;
                log += '--- The controller restarted ---\n';
                return true;
            }
        }
        if (!part.text) return false;
        // Stays at the end, unless somebody scrolled up to read
        const atEnd = !box || box.scrollHeight - box.scrollTop - box.clientHeight < 24;
        log = (log + part.text).slice(-MAX_LOG);
        end = part.end;
        if (atEnd) {
            await tick();
            box?.scrollTo({ top: box.scrollHeight });
        }
        return true;
    }

    async function loadResets() {
        const response = await apiRequest<{ resets: BoardReset[] }>(ENDPOINTS.RESETS);
        if (response.data) resets = response.data.resets;
    }

    onMount(() => {
        let timer: ReturnType<typeof setTimeout>;
        let open = true;
        async function run() {
            const more = await follow();
            if (open) timer = setTimeout(run, more ? 0 : FOLLOW_MS);
        }
        run();
        return () => {
            open = false;
            clearTimeout(timer);
        };
    });

    function when(reset: BoardReset): string {
        const ran = reset.ranSeconds === undefined ? '' : `after ${uptimeLabel(reset.ranSeconds)}`;
        return [reset.time ? new Date(reset.time * 1000).toLocaleString() : '', ran].filter(Boolean).join(', ');
    }
</script>

<BackButton label="Status" {onBack}/>

<PageHeader title="Logs">
    {#snippet actions()}
        <a class="btn" href={ENDPOINTS.REPORT} download="matrix-report.txt">Save report</a>
    {/snippet}
</PageHeader>

{#if failure && !restartStore.away}
    <div class="mb-4"><Alert {...failure}/></div>
{/if}

<div class="grid gap-4">
    <section class="card">
        <h2 class="section-header">Log</h2>
        <!-- svelte-ignore a11y_no_noninteractive_tabindex (so that the keyboard can scroll it) -->
        <pre bind:this={box} tabindex="0" aria-label="Log" class="mx-4 mt-1 mb-4 h-80 overflow-auto rounded-field bg-fill p-3 font-mono text-xs leading-relaxed select-text">{log || 'Nothing yet'}</pre>
        <p class="section-footer">Follows the controller while this page is open. Each line starts with the seconds since it started.</p>
    </section>

    <section class="card">
        <h2 class="section-header">Restarts</h2>
        <div class="grouped">
            {#each resets ?? [] as reset}
                <details class="grouped-row block">
                    <summary class="cursor-pointer py-1.5">
                        <span class={reset.fault ? 'font-medium text-warning' : ''}>{humanize(reset.reason)}</span>
                        <span class="note">{when(reset) || 'Nothing is known about the time before'}</span>
                    </summary>
                    <div class="grid gap-1 pt-1 pb-3 text-sm break-words text-dim select-text">
                        {#if reset.note}<p>{reset.note}</p>{/if}
                        {#if reset.version}<p>Firmware {reset.version}{reset.app ? `, showing ${reset.app}` : ''}</p>{/if}
                        {#if reset.heapFree !== undefined}
                            <p>Free heap {formatBytes(reset.heapFree)}, lowest {formatBytes(reset.heapLowest ?? 0)}, largest block {formatBytes(reset.heapLargest ?? 0)}</p>
                        {/if}
                        {#if reset.crash}
                            <p>{reset.crash.what}, in task {reset.crash.task || 'unknown'} on core {reset.crash.core}</p>
                            <p class="font-mono text-xs">{reset.crash.backtrace.join(' ')}</p>
                        {/if}
                        {#if reset.log}<pre class="overflow-x-auto rounded-field bg-fill p-3 font-mono text-xs">{reset.log}</pre>{/if}
                    </div>
                </details>
            {:else}
                <div class="grouped-row text-dim">{resets ? 'None yet' : 'Loading...'}</div>
            {/each}
        </div>
    </section>
</div>
