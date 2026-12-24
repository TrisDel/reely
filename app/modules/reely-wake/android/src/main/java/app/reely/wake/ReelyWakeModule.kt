package app.reely.wake

import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress

// Wake-on-LAN: the "magic packet" (6 × FF, then the MAC address 16 times),
// broadcast over UDP so a box that is switched off (its network card still
// listening) starts. Android lets an app broadcast without a permission.
class ReelyWakeModule : Module() {
  override fun definition() = ModuleDefinition {
    Name("ReelyWake")

    // mac "aa:bb:cc:dd:ee:ff"; addresses: where to send it, e.g. the box's
    // network's broadcast address ("192.168.1.255") and "255.255.255.255".
    // Returns how many were sent. Runs off the main thread (AsyncFunction).
    AsyncFunction("wake") { mac: String, addresses: List<String> ->
      val parts = mac.split(':', '-')
      if (parts.size != 6) throw IllegalArgumentException("not a MAC address: $mac")
      val bytes = parts.map { it.toInt(16).toByte() }
      val packet = ByteArray(6 + 16 * 6)
      for (i in 0 until 6) packet[i] = 0xFF.toByte()
      for (r in 0 until 16) for (i in 0 until 6) packet[6 + r * 6 + i] = bytes[i]
      var sent = 0
      DatagramSocket().use { socket ->
        socket.broadcast = true
        for (address in addresses) {
          for (port in intArrayOf(9, 7)) {
            try {
              socket.send(DatagramPacket(packet, packet.size, InetAddress.getByName(address), port))
              sent++
            } catch (e: Exception) {
              // another address may still work
            }
          }
        }
      }
      if (sent == 0) throw IllegalStateException("couldn't send on this network")
      sent
    }
  }
}
