package io.github.cricastrocoli.tp4droid;

import android.content.Context;
import android.net.wifi.WifiManager;

import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.util.ArrayList;
import java.util.List;

// Lists the 2-player races waiting on the local network: a host announces itself twice a
// second ("TP4D 1 <game> <port> <name>" on UDP port 47821, see src/netplay.c) until someone
// joins. Android drops broadcasts unless a multicast lock is held, so one is while listening.
// Some handhelds' Wi-Fi still sleeps through broadcasts, so the lobby also asks every second
// ("TP4D-SEEK 1" to the game port) and a waiting host answers it directly.
final class NetLobby {
    static final int BEACON_PORT = 47821, GAME_PORT = 47820;

    static final class Host {
        final String address, name;
        final int game, port;
        long seen;
        Host(String address, int port, int game, String name) {
            this.address = address; this.port = port; this.game = game; this.name = name;
        }
    }

    interface Listener { void changed(); }

    private final Context context;
    private final Listener listener;
    private final List<Host> hosts = new ArrayList<>();
    private volatile boolean running;
    private DatagramSocket socket;
    private WifiManager.MulticastLock lock;
    private WifiManager.WifiLock wifiLock;

    NetLobby(Context c, Listener l) { context = c; listener = l; }

    synchronized List<Host> hosts() {
        long now = System.currentTimeMillis();
        hosts.removeIf(h -> now - h.seen > 3000);
        return new ArrayList<>(hosts);
    }

    void start() {
        if (running) return;
        running = true;
        WifiManager wifi = (WifiManager) context.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wifi != null) {
            lock = wifi.createMulticastLock("tp4droid-lobby");
            lock.setReferenceCounted(false);
            lock.acquire();
        }
        wifiLock = wifiLock(context);
        new Thread(this::listen, "lobby").start();
    }

    void stop() {
        running = false;
        if (socket != null) socket.close();
        if (lock != null && lock.isHeld()) lock.release();
        if (wifiLock != null && wifiLock.isHeld()) wifiLock.release();
    }

    // Wi-Fi without power saving (the lowest latency the device offers), for the lobby and the
    // race; the caller releases it.
    @SuppressWarnings("deprecation")
    static WifiManager.WifiLock wifiLock(Context c) {
        WifiManager wifi = (WifiManager) c.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wifi == null) return null;
        int mode = android.os.Build.VERSION.SDK_INT >= 29 ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                : WifiManager.WIFI_MODE_FULL_HIGH_PERF;
        WifiManager.WifiLock l = wifi.createWifiLock(mode, "tp4droid-race");
        l.setReferenceCounted(false);
        try { l.acquire(); } catch (RuntimeException e) { return null; }
        return l;
    }

    // "Anyone hosting?" to the whole network and to each network's own broadcast address.
    private void seek() {
        byte[] q = "TP4D-SEEK 1".getBytes();
        java.util.List<InetAddress> to = new ArrayList<>();
        try {
            to.add(InetAddress.getByName("255.255.255.255"));
            for (NetworkInterface n : java.util.Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!n.isUp() || n.isLoopback()) continue;
                for (InterfaceAddress a : n.getInterfaceAddresses()) {
                    if (a.getBroadcast() != null) to.add(a.getBroadcast());
                }
            }
        } catch (Exception ignored) {
        }
        for (InetAddress a : to) {
            try { socket.send(new DatagramPacket(q, q.length, a, GAME_PORT)); } catch (Exception ignored) { }
        }
    }

    private void listen() {
        try {
            socket = new DatagramSocket(null);
            socket.setReuseAddress(true);
            socket.setBroadcast(true);
            socket.setSoTimeout(1000);
            socket.bind(new InetSocketAddress(BEACON_PORT));
            byte[] buf = new byte[512];
            long lastTick = 0, lastSeek = 0;
            while (running) {
                boolean changed = false;
                if (System.currentTimeMillis() - lastSeek > 1000) {
                    lastSeek = System.currentTimeMillis();
                    seek();
                }
                try {
                    DatagramPacket p = new DatagramPacket(buf, buf.length);
                    socket.receive(p);
                    String[] f = new String(p.getData(), 0, p.getLength(), "UTF-8").trim().split(" ", 5);
                    if (f.length >= 4 && f[0].equals("TP4D") && f[1].equals("1")) {
                        String addr = p.getAddress().getHostAddress();
                        changed = seen(addr, Integer.parseInt(f[3]), Integer.parseInt(f[2]), f.length > 4 ? f[4] : addr);
                    }
                } catch (java.net.SocketTimeoutException ignored) {
                } catch (NumberFormatException ignored) {
                }
                long now = System.currentTimeMillis();
                if (changed || now - lastTick > 1000) {
                    lastTick = now;
                    listener.changed();
                }
            }
        } catch (Exception e) {
            // The port is in use or there's no network: the list stays empty.
        } finally {
            if (socket != null) socket.close();
        }
    }

    private synchronized boolean seen(String addr, int port, int game, String name) {
        for (Host h : hosts) {
            if (h.address.equals(addr) && h.port == port) { h.seen = System.currentTimeMillis(); return false; }
        }
        Host h = new Host(addr, port, game, name);
        h.seen = System.currentTimeMillis();
        hosts.add(h);
        return true;
    }
}
