<script lang="ts">
    import type {AppRotation, AppsState} from "$lib/interfaces";
    import {apiRequest} from "$lib/api";
    import type {Failure} from "$lib/failures";
    import {appsStore} from "$lib/services/apps.svelte";
    import {busyStore} from "$lib/services/busy.svelte";
    import {rotationForm as form} from "$lib/services/form.svelte";
    import {ENDPOINTS} from "$lib/config";
    import {durationLabel} from "$lib/format";
    import Alert from "$lib/Alert.svelte";
    import AppIcon from "$lib/AppIcon.svelte";
    import BackButton from "$lib/BackButton.svelte";
    import Icon from "$lib/Icon.svelte";
    import PageHeader from "$lib/PageHeader.svelte";
    import SaveBar from "$lib/SaveBar.svelte";

    let { apps, failure, onRetry, onBack }: {
        apps: AppsState,
        // Why starting the rotation or loading the apps failed
        failure: Failure | null,
        onRetry?: () => void,
        onBack: () => void
    } = $props();

    const DURATIONS = [5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600];
    const DEFAULT_SECONDS = 30;

    let rotating = $derived(apps.rotation.enabled);
    let turns = $derived(form.values!.apps);
    let others = $derived(apps.apps.filter(({ id }) => !turns.some(turn => turn.id === id)));
    const appOf = (id: string) => apps.apps.find(app => app.id === id);

    function move(index: number, by: number) {
        const [turn] = turns.splice(index, 1);
        turns.splice(index + by, 0, turn);
    }

    function save(): Promise<boolean> {
        return busyStore.run(() => form.save(
            ({ apps }) => apiRequest<AppRotation>(ENDPOINTS.APP_ROTATION, "POST", { apps }),
            async change => {
                // The list on the Apps page shows it too, and without two apps the rotation has ended
                await appsStore.load();
                if (change.data) return { data: { apps: change.data.apps }, error: null };
                const current = await apiRequest<AppsState>(ENDPOINTS.APPS);
                return { ...current, data: current.data && { apps: current.data.rotation.apps } };
            }));
    }

    async function toggle() {
        if (!rotating && form.dirty && !await save()) return;
        await appsStore.rotate(!rotating);
    }
</script>

{#snippet label(id: string)}
    {@const app = appOf(id)}
    <span class="text-dim"><AppIcon icon={app?.package?.icon}/></span>
    <span class="min-w-0 truncate">{app?.name ?? id}</span>
{/snippet}

<BackButton label="Apps" {onBack}/>

<PageHeader title="Rotation" subtitle={rotating ? `Now showing ${appOf(apps.active ?? '')?.name ?? 'nothing'}` : undefined}/>

<div class="grid max-w-170 gap-4">

    {#if failure}<Alert {...failure} onAction={onRetry}/>{/if}

    <div class="grid gap-2">
        <button type="button" class="btn btn-large lg:justify-self-start lg:px-7 {rotating ? '' : 'btn-primary'}"
                disabled={busyStore.active || form.outdated || (!rotating && turns.length < 2)} onclick={toggle}>
            {rotating ? 'Stop rotation' : 'Start rotation'}
        </button>
        <p class="note">
            {rotating ? 'The app on the panel stays when you stop.' : turns.length < 2 ? 'Add at least two apps to start.' : 'It also goes on after a restart. Showing one app yourself stops it.'}
        </p>
    </div>

    {#if turns.length > 0}
        <section class="card">
            <h2 class="section-header">Take turns</h2>
            <ul class="grouped">
                {#each turns as turn, i (turn.id)}
                    {@const name = appOf(turn.id)?.name ?? turn.id}
                    <li class="grouped-row">
                        {@render label(turn.id)}
                        <span class="ml-auto flex shrink-0 items-center">
                            <select bind:value={turn.seconds} aria-label="Time for {name}" class="input mr-1 w-auto px-2">
                                <!-- One that was set outside the UI stays -->
                                {#each DURATIONS.includes(turn.seconds) ? DURATIONS : [...DURATIONS, turn.seconds].sort((a, b) => a - b) as seconds (seconds)}
                                    <option value={seconds}>{durationLabel(seconds)}</option>
                                {/each}
                            </select>
                            {#each [{ by: -1, way: 'up', turned: '-rotate-90' }, { by: 1, way: 'down', turned: 'rotate-90' }] as { by, way, turned }}
                                <button type="button" class="grid h-10 w-8 place-items-center text-dim hover:text-base-content disabled:opacity-25"
                                        aria-label="Move {name} {way}" disabled={!turns[i + by]} onclick={() => move(i, by)}>
                                    <Icon name="chevron" class="size-4 {turned}" strokeWidth={2}/>
                                </button>
                            {/each}
                            <button type="button" class="grid h-10 w-8 place-items-center text-error" aria-label="Remove {name}" onclick={() => turns.splice(i, 1)}>
                                <Icon name="minus" class="size-5" strokeWidth={2}/>
                            </button>
                        </span>
                    </li>
                {/each}
            </ul>
            <p class="section-footer">An app that has stopped is skipped.</p>
        </section>
    {/if}

    {#if others.length > 0}
        <section class="card">
            <h2 class="section-header">Not in the rotation</h2>
            <ul class="grouped">
                {#each others as app (app.id)}
                    <li class="grouped-row">
                        {@render label(app.id)}
                        <button type="button" class="btn ml-auto" aria-label="Add {app.name}"
                                onclick={() => turns.push({ id: app.id, seconds: DEFAULT_SECONDS })}>Add</button>
                    </li>
                {/each}
            </ul>
        </section>
    {/if}

    <SaveBar {form} onSave={save}/>

</div>
