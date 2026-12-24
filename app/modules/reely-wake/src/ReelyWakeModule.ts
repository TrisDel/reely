import { NativeModule, requireOptionalNativeModule } from 'expo';

declare class ReelyWakeModule extends NativeModule<Record<string, never>> {
  /** Wake-on-LAN: sends the magic packet for `mac` to each address (ports 9 and 7). */
  wake(mac: string, addresses: string[]): Promise<number>;
}

// Android only for now: an iPhone needs Apple's multicast entitlement to
// broadcast, so there it isn't built in (null).
export default requireOptionalNativeModule<ReelyWakeModule>('ReelyWake');
