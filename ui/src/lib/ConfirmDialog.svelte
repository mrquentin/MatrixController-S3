<script lang="ts">
    import {untrack} from "svelte";
    import {navigation} from "$lib/services/navigation.svelte";

    // Alert-style confirmation: the action only runs once the user accepts it
    let { open = $bindable(false), title, message, confirmLabel, destructive = false, onConfirm }: {
        open?: boolean,
        title: string,
        message: string,
        confirmLabel: string,
        destructive?: boolean,
        onConfirm: () => void
    } = $props();

    let dialog: HTMLDialogElement;

    $effect(() => {
        if (open && !dialog.open) dialog.showModal();
        else if (!open && dialog.open) dialog.close();
    });

    $effect(() => {
        if (open) return untrack(() => navigation.openDialog(() => {
            open = false;
            return true;
        }));
    });

    function confirm() {
        open = false;
        onConfirm();
    }
</script>

<!-- Escape and the backdrop both cancel -->
<dialog bind:this={dialog} class="modal" onclose={() => open = false}>
    <div class="dialog-box">
        <h3 class="text-lg font-semibold wrap-anywhere">{title}</h3>
        <p class="mt-1 text-sm text-dim">{message}</p>
        <div class="dialog-actions">
            <button type="button" class="btn btn-large" onclick={() => open = false}>Cancel</button>
            <button type="button" class="btn btn-large {destructive ? 'btn-destructive' : 'btn-primary'}" onclick={confirm}>
                {confirmLabel}
            </button>
        </div>
    </div>
    <form method="dialog" class="modal-backdrop"><button>Cancel</button></form>
</dialog>
