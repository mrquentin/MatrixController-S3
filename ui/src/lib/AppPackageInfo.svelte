<script lang="ts">
    import type {AppInfo, AppPackage} from "$lib/interfaces";
    import {catalogStore} from "$lib/services/catalog.svelte";
    import {describePermissions} from "$lib/permissions";
    import PasswordDialog, {type Change} from "$lib/PasswordDialog.svelte";

    // An installed app's version and permissions, with updating and removing it
    let { app, info, onBack }: { app: AppInfo, info: AppPackage, onBack: () => void } = $props();

    let change = $state<Change | null>(null);
    let update = $derived(catalogStore.updateFor(app));

    function askUpdate() {
        const next = update!;
        const added = describePermissions(next.permissions).filter(line => !describePermissions(info.permissions).includes(line));
        change = {
            title: `Update ${app.name} to ${next.version}?`,
            message: added.length ? 'The new version may also do this:' : `Its settings are kept. If it doesn't work, the controller goes back to ${info.version}.`,
            details: added,
            confirmLabel: 'Update',
            run: () => catalogStore.install(info.source, next),
        };
    }

    function askRollBack() {
        change = {
            title: `Go back to ${info.previousVersion}?`,
            message: 'With the settings it had before the update.',
            confirmLabel: 'Go back',
            run: () => catalogStore.rollBack(app.id),
        };
    }

    function askRemove(settings: boolean) {
        change = {
            title: `Remove ${app.name}?`,
            message: settings ? 'Its settings are deleted too.' : 'Its settings are kept for when you install it again.',
            confirmLabel: 'Remove',
            destructive: true,
            run: async () => {
                const problem = await catalogStore.remove(app.id, settings);
                if (!problem) onBack();
                return problem;
            },
        };
    }
</script>

<section>
    <h2 class="section-header">About</h2>
    <div class="grouped">
        <div class="grouped-row">
            <span>Version</span>
            <span class="row-value select-text">{info.version}</span>
        </div>
        <div class="grouped-row">
            <span class="shrink-0">From</span>
            <span class="row-value truncate">{info.source || 'A file'}</span>
        </div>
        {#if update}
            <button type="button" class="grouped-row pressable-row font-semibold text-primary" onclick={askUpdate}>Update to {update.version}</button>
        {/if}
        {#if info.previousVersion}
            <button type="button" class="grouped-row pressable-row text-primary" onclick={askRollBack}>Go back to {info.previousVersion}</button>
        {/if}
        <button type="button" class="grouped-row pressable-row text-error" onclick={() => askRemove(false)}>Remove app</button>
        <button type="button" class="grouped-row pressable-row text-error" onclick={() => askRemove(true)}>Remove app and its settings</button>
    </div>
    <p class="section-footer">{describePermissions(info.permissions).join('. ')}.</p>
</section>

<PasswordDialog bind:change/>
