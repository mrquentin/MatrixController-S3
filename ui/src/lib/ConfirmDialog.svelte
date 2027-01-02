<script lang="ts">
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

    function confirm() {
        open = false;
        onConfirm();
    }
</script>

<!-- Escape and the backdrop both cancel -->
<dialog bind:this={dialog} class="modal modal-middle" onclose={() => open = false}>
    <!-- The hairline keeps the box apart from a black page in dark mode -->
    <div class="modal-box dialog-box">
        <h3 class="text-[1.0625rem] font-semibold wrap-anywhere">{title}</h3>
        <p class="mt-1 text-[0.875rem] leading-snug text-base-content/70">{message}</p>
        <div class="dialog-actions">
            <button type="button" class="dialog-button" onclick={() => open = false}>Cancel</button>
            <button type="button" class="dialog-button {destructive ? 'dialog-button-destructive' : 'dialog-button-primary'}" onclick={confirm}>
                {confirmLabel}
            </button>
        </div>
    </div>
    <form method="dialog" class="modal-backdrop"><button>Cancel</button></form>
</dialog>
