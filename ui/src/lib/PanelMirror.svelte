<script lang="ts">
    import {ledPanel} from "./led";
    import {watchPanel, type PanelFrame} from "./mirror";

    // One lost answer is nothing to mention, the next one is usually fine
    const FAILURES_SHOWN = 3;

    let { title = "What the panel shows now" }: { title?: string } = $props();

    let open = $state(false);
    let hidden = $state(document.hidden);
    let seen = $state(false);
    let failures = $state(0);
    let error = $state('');
    let canvas = $state<HTMLCanvasElement>();

    let problem = $derived(failures >= FAILURES_SHOWN ? error : '');

    // Asks the board for pictures only while somebody can see them
    $effect(() => {
        if (!open || hidden || !canvas) return;
        const target = canvas;
        let show: ReturnType<typeof ledPanel> | undefined;
        failures = 0;
        return watchPanel((frame: PanelFrame) => {
            show ??= ledPanel(target, frame.width, frame.height);
            show(frame.rgb);
            seen = true;
            failures = 0;
        }, message => {
            error = message;
            failures++;
        });
    });

    function toggle() {
        open = !open;
        seen = false;
    }
</script>

<svelte:document onvisibilitychange={() => hidden = document.hidden}/>

<section class="mb-8">
    <h2 class="section-header">Live view</h2>
    <div class="grouped">
        <button type="button" class="grouped-row pressable-row w-full text-left" aria-expanded={open} onclick={toggle}>
            <span>{title}</span>
            <span class="row-value text-primary">{open ? 'Hide' : 'Show'}</span>
        </button>
        {#if open}
            <div class="bg-black p-3">
                <canvas bind:this={canvas} width="1280" height="640" aria-label="Live picture of the panel"
                        class="block w-full transition-opacity {seen && !problem ? '' : 'opacity-30'}"></canvas>
                <p class="mt-2 text-center text-[0.8125rem] text-white/60" role="status">
                    {#if problem}{problem}. Trying again…{:else if !seen}Waiting for a picture…{:else}Live{/if}
                </p>
            </div>
        {/if}
    </div>
</section>
