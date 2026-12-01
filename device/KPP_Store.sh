#!/bin/sh
# Name: KPP Store
# Author: Daniel
#
# Opens the Kindle Store. With KPP chrome running, the store loads with the
# new top/bottom bars (the store content itself is the 5.12 mesquite store).

lipc-set-prop com.lab126.appmgrd start "app://com.lab126.store/?source=pillow" >/dev/null 2>&1
