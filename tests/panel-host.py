#!/usr/bin/env python3
"""Host two Brhysk menu applets from the running brisk-menu factory in two
socket windows laid out like a bottom panel, so the smoke test can click them."""
import time
import gi
gi.require_version('Gtk', '3.0')
from gi.repository import Gtk
import dbus

bus = dbus.SessionBus()
obj = bus.get_object('org.mate.panel.applet.BriskMenuFactory',
                     '/org/mate/panel/applet/BriskMenuFactory')
iface = dbus.Interface(obj, 'org.mate.panel.applet.AppletFactory')

for i in range(2):
    win = Gtk.Window(type=Gtk.WindowType.TOPLEVEL)
    win.set_title('BriskPanel%d' % i)
    win.move(i * 160, 700)
    win.set_size_request(160, 40)
    sock = Gtk.Socket()
    win.add(sock)
    win.show_all()
    _applet, _oop, xid, _uid = iface.GetApplet('BriskMenu', 0, {})
    sock.add_id(xid)

Gtk.main()