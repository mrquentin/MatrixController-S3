import type {AppPermissions} from "$lib/interfaces";

// What an app may do, in words
export function describePermissions(permissions: AppPermissions | undefined): string[] {
    const { hosts = [], lan = '' } = permissions ?? {};
    const list = hosts.map(host => `Connects to ${host}`);
    if (lan) list.push('Connects to a device on your network, at the address you set');
    return list.length ? list : ["Doesn't use the network"];
}
