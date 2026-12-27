# Copyright (C) 2017-2019 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import atexit
import json
import logging
import os
import plistlib
import re
import time

from webkitcorepy import Version, Timeout

from webkitpy.common import hang_diagnostics
from webkitpy.common.memoized import memoized
from webkitpy.common.system.executive import ScriptError
from webkitpy.common.system.systemhost import SystemHost
from webkitpy.port.config import apple_additions
from webkitpy.port.device import Device
from webkitpy.xcode.device_type import DeviceType
from webkitpy.xcode.simulator_daemons import disabled_launchd_jobs, keyboard_preferences, quiet_logging_preferences

try:
    from plistlib import load as readPlist
except ImportError:
    from plistlib import readPlist

_log = logging.getLogger(__name__)


class DeviceRequest(object):

    def __init__(self, device_type, use_booted_simulator=True, use_existing_simulator=True, allow_incomplete_match=False, merge_requests=False):
        self.device_type = device_type
        self.use_booted_simulator = use_booted_simulator
        self.use_existing_simulator = use_existing_simulator
        self.allow_incomplete_match = allow_incomplete_match  # When matching booted simulators, only force the software_variant to match.
        self.merge_requests = merge_requests  # Allow a single booted simulator to fullfil multiple requests.


class SimulatedDeviceManager(object):
    class Runtime(object):
        def __init__(self, runtime_dict):
            self.root = runtime_dict['runtimeRoot']
            self.build_version = runtime_dict['buildversion']
            self.os_variant = runtime_dict['name'].split(' ')[0]
            self.version = Version.from_string(runtime_dict['version'])
            self.identifier = runtime_dict['identifier']
            self.name = runtime_dict['name']

    AVAILABLE_RUNTIMES = []
    AVAILABLE_DEVICES = []
    INITIALIZED_DEVICES = None

    SIMULATOR_BOOT_TIMEOUT = 600

    MEMORY_ESTIMATE_PER_SIMULATOR_INSTANCE = 2 * (1024 ** 3)  # 2GB a simulator.
    CPU_ESTIMATE_PER_SIMULATOR_INSTANCE = 1
    PROCESS_COUNT_ESTIMATE_PER_SIMULATOR_INSTANCE = 125

    # Testing on iMac Pros has indicated that more than 12 simulators, even if we seem to have enough resources for them,
    # results in diminishing returns.
    MAX_NUMBER_OF_SIMULATORS = 12

    xcrun = '/usr/bin/xcrun'
    simulator_device_path = '~/Library/Developer/CoreSimulator/Devices'

    # DeviceHub ignores -PasteboardAutomaticSync and reads pasteboardSyncEnabled, on by default, from a dictionary named by
    # each device's UDID. Only a property list boolean counts.
    SIMULATOR_UI_APPS = (
        ('../Applications/DeviceHub.app', [], {'pasteboardSyncEnabled': False}, 'DeviceHub', False),  # Xcode 27 and later
        ('Applications/Simulator.app', ['-PasteboardAutomaticSync', '0', '-EnableKeyboardSync', 'NO'], {}, 'Simulator', True),  # Xcode 26 and earlier
    )
    SIMULATOR_UI_EXIT_TIMEOUT = 10

    launchd_state_path = '/private/var/tmp/com.apple.CoreSimulator.SimDevice.{}'
    _device_identifier_to_name = {}
    _managed_simulator_ui_process = None
    _last_updated_state = 0

    @staticmethod
    def _create_runtimes(runtimes):
        result = []
        for runtime in runtimes:
            if runtime.get('availability') != '(available)' and runtime.get('isAvailable') != 'YES' and runtime.get('isAvailable') != True:
                continue
            try:
                result.append(SimulatedDeviceManager.Runtime(runtime))
            except (ValueError, AssertionError):
                continue
        return result

    @staticmethod
    def _create_device_with_runtime(host, runtime, device_info):
        if device_info.get('availability') != '(available)' and device_info.get('isAvailable') != 'YES' and device_info.get('isAvailable') != True:
            return None

        # Check existing devices.
        for device in SimulatedDeviceManager.AVAILABLE_DEVICES:
            if device.udid == device_info['udid']:
                return device

        # Check that the device.plist exists
        device_plist = host.filesystem.expanduser(host.filesystem.join(SimulatedDeviceManager.simulator_device_path, device_info['udid'], 'device.plist'))
        if not host.filesystem.isfile(device_plist):
            return None

        # Find device type. If we can't parse the device type, ignore this device.
        try:
            device_type_string = SimulatedDeviceManager._device_identifier_to_name[readPlist(host.filesystem.open_binary_file_for_reading(device_plist))['deviceType']]
            device_type = DeviceType.from_string(device_type_string, runtime.version)
            device_type.software_variant = runtime.os_variant
        except (ValueError, AssertionError):
            return None

        result = Device(SimulatedDevice(
            name=device_info['name'],
            udid=device_info['udid'],
            host=host,
            device_type=device_type,
            build_version=runtime.build_version,
            runtime_root=runtime.root,
        ))
        SimulatedDeviceManager.AVAILABLE_DEVICES.append(result)
        return result

    @staticmethod
    def populate_available_devices(host=None):
        host = host or SystemHost.get_default()
        if not host.platform.is_mac():
            return

        try:
            with hang_diagnostics.watch('simctl list', at=(90, 300)):
                simctl_json = json.loads(host.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'list', '--json'], decode_output=False, return_stderr=False))
        except (ValueError, ScriptError):
            _log.error('Failed to decode json output')
            return

        SimulatedDeviceManager._device_identifier_to_name = {device['identifier']: device['name'] for device in simctl_json['devicetypes']}
        SimulatedDeviceManager.AVAILABLE_RUNTIMES = SimulatedDeviceManager._create_runtimes(simctl_json['runtimes'])

        SimulatedDeviceManager._last_updated_state = time.time()
        for runtime in SimulatedDeviceManager.AVAILABLE_RUNTIMES:
            # Needed for <rdar://problem/47122965>
            devices = []
            if isinstance(simctl_json['devices'], list):
                for devices_for_runtime in simctl_json['devices']:
                    if devices_for_runtime['name'] == runtime.name:
                        devices = devices_for_runtime['devices']
                        break
            else:
                devices = simctl_json['devices'].get(runtime.name, None) or simctl_json['devices'].get(runtime.identifier, [])

            for device_json in devices:
                device = SimulatedDeviceManager._create_device_with_runtime(host, runtime, device_json)
                if not device:
                    continue

                # Update device state from simctl output.
                device.platform_device._state = SimulatedDevice.NAME_FOR_STATE.index(device_json['state'].upper())
        return

    @staticmethod
    def available_devices(host=None, udids=None):
        host = host or SystemHost.get_default()
        if SimulatedDeviceManager.AVAILABLE_DEVICES == []:
            SimulatedDeviceManager.populate_available_devices(host)
        return SimulatedDeviceManager.AVAILABLE_DEVICES

    @staticmethod
    def device_by_filter(filter, host=None):
        host = host or SystemHost.get_default()
        result = []
        for device in SimulatedDeviceManager.available_devices(host):
            if filter(device):
                result.append(device)
        return result

    @staticmethod
    def _find_existing_uninitialized_device_for_request(request):
        # type: (DeviceRequest) -> DeviceRequest | None
        '''Finds an existing, eligible, and uninitialized device that satisfies the passed request.

        Arguments:
            request (`DeviceRequest`): The details of the device request.
        '''

        if not request.use_existing_simulator:
            return None
        for device in SimulatedDeviceManager.AVAILABLE_DEVICES:
            # One of the INITIALIZED_DEVICES may be None, so we can't just use __eq__
            for initialized_device in SimulatedDeviceManager.INITIALIZED_DEVICES:
                if isinstance(initialized_device, Device) and device == initialized_device:
                    device = None
                    break
            if device and request.device_type == device.device_type and not device.platform_device.is_booted_or_booting():
                return device
        return None

    @staticmethod
    def _find_available_name(name_base):
        created_index = 0
        while True:
            name = u'{} {}'.format(name_base, created_index)
            created_index += 1
            for device in SimulatedDeviceManager.INITIALIZED_DEVICES:
                if device is None:
                    continue
                if device.platform_device.name == name:
                    break
            else:
                return name

    @staticmethod
    def get_runtime_for_device_type(device_type):
        # Search for an available runtime that best matches the provided device type
        candidate = None
        for runtime in SimulatedDeviceManager.AVAILABLE_RUNTIMES:
            if runtime.os_variant != device_type.software_variant:
                continue
            if device_type.software_version and runtime.version.major != device_type.software_version.major:
                continue
            if device_type.software_version and runtime.version < device_type.software_version:
                continue
            if not candidate or runtime.version < candidate.version:
                candidate = runtime
        return candidate

    @staticmethod
    def _disambiguate_device_type(device_type):
        # Copy by value since we do not want to modify the DeviceType passed in.
        full_device_type = DeviceType(
            hardware_family=device_type.hardware_family,
            hardware_type=device_type.hardware_type,
            software_version=device_type.software_version,
            software_variant=device_type.software_variant)

        runtime = SimulatedDeviceManager.get_runtime_for_device_type(full_device_type)
        assert runtime is not None
        full_device_type.software_version = runtime.version

        if full_device_type.hardware_family is None:
            # We use the existing devices to determine a legal family if no family is specified
            for device in SimulatedDeviceManager.AVAILABLE_DEVICES:
                if device.device_type == full_device_type:
                    full_device_type.hardware_family = device.device_type.hardware_family
                    break

        if full_device_type.hardware_type is None:
            # Again, we use the existing devices to determine a legal hardware type
            for device in SimulatedDeviceManager.AVAILABLE_DEVICES:
                if device.device_type == full_device_type:
                    full_device_type.hardware_type = device.device_type.hardware_type
                    break

        if not full_device_type.hardware_family or not full_device_type.hardware_type:
            # If we couldn't define a device with existing devices, pick the newest matching device type
            for _, type_name in reversed(SimulatedDeviceManager._device_identifier_to_name.items()):
                candidate = DeviceType.from_string(type_name)
                if candidate == full_device_type:
                    full_device_type.hardware_family = candidate.hardware_family
                    full_device_type.hardware_type = candidate.hardware_type
                    break

        full_device_type.check_consistency()
        return full_device_type

    @staticmethod
    def _get_device_identifier_for_type(device_type):
        type_name_for_request = u'{}{}'.format(
            device_type.hardware_family.lower(),
            ' {}'.format(device_type.standardized_hardware_type.lower()) if device_type.standardized_hardware_type else '',
        )
        for type_id, type_name in SimulatedDeviceManager._device_identifier_to_name.items():
            if DeviceType.standardize_hardware_type(type_name).lower() == type_name_for_request:
                return type_id
        return None

    @classmethod
    def _create_or_find_device_for_request(cls, request, host=None, name_base='Managed'):
        assert isinstance(request, DeviceRequest)
        host = host or SystemHost.get_default()

        device = cls._find_existing_uninitialized_device_for_request(request)
        if device:
            return device

        name = cls._find_available_name(name_base)
        device_type = cls._disambiguate_device_type(request.device_type)
        runtime = cls.get_runtime_for_device_type(device_type)
        device_identifier = cls._get_device_identifier_for_type(device_type)

        assert runtime is not None
        assert device_identifier is not None

        for device in cls.available_devices(host):
            if device.platform_device.name == name and device.platform_device.device_type == device_type:
                device.platform_device._delete()
                break

        _log.debug(u"Creating device '{}', of type {}".format(name, device_type))
        with hang_diagnostics.watch('simctl create', at=(60, 300)):
            host.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'create', name, device_identifier, runtime.identifier])

        # We just added a device, so our list of _available_devices needs to be re-synced.
        cls.populate_available_devices(host)
        for device in cls.available_devices(host):
            if device.platform_device.name == name and device.platform_device.device_type == device_type:
                device.platform_device.managed_by_script = True
                device.platform_device.write_quiet_logging_preferences()
                device.platform_device.write_keyboard_preferences()
                return device
        return None

    @staticmethod
    def _does_fulfill_request(device, requests, allow_shutdown_devices=False):
        if not allow_shutdown_devices and not device.platform_device.is_booted_or_booting():
            return None

        # Exact match.
        for request in requests:
            if not request.use_booted_simulator and not allow_shutdown_devices:
                continue
            if request.device_type == device.device_type:
                _log.debug(u"The request for '{}' matched {} exactly".format(request.device_type, device))
                return request

        # Contained-in match.
        for request in requests:
            if not request.use_booted_simulator and not allow_shutdown_devices:
                continue
            if device.device_type in request.device_type:
                _log.debug(u"The request for '{}' fuzzy-matched {}".format(request.device_type, device))
                return request

        # DeviceRequests are compared by reference
        requests_copy = [request for request in requests]

        # Check for an incomplete match
        # This is usually used when we don't want to take the time to start a simulator and would
        # rather use the one the user has already started, even if it isn't quite what we're looking for.
        for request in requests_copy:
            if (not request.use_booted_simulator and not allow_shutdown_devices) or not request.allow_incomplete_match:
                continue
            if request.device_type.software_variant == device.device_type.software_variant:
                _log.warn(u"The request for '{}' incomplete-matched {}".format(request.device_type, device))
                _log.warn(u"This may cause unexpected behavior in code that expected the device type {}".format(request.device_type))
                return request
        return None

    @staticmethod
    def _wait_until_device_in_state(device, state, deadline):
        while device.platform_device.state(force_update=True) != state:
            _log.debug(u'Waiting on {} to enter state {}...'.format(device, SimulatedDevice.NAME_FOR_STATE[state]))
            time.sleep(1)
            if time.time() > deadline:
                raise RuntimeError('Timed out while waiting for all devices to boot')

    @staticmethod
    def _wait_until_device_is_usable(device, deadline):
        _log.debug(u'Waiting until {} is usable'.format(device))
        with hang_diagnostics.watch('Waiting until {} is usable'.format(device.udid), at=(120, 300), udid=device.udid):
            state = device.platform_device.is_usable(force_update=True)
            while not state:
                if state is None:
                    raise RuntimeError(u'{} will never become healthy'.format(device))
                if time.time() > deadline:
                    raise RuntimeError(u'Timed out while waiting for {} to become usable'.format(device))
                time.sleep(1)
                state = device.platform_device.is_usable(force_update=True)

    @staticmethod
    def _configure_launchd_before_booting(device, host):
        """Puts the device's launchd configuration in place before the simulator starts.

        launchd_sim reads its configuration as it starts, so what is written here applies to the boot itself rather
        than having to be applied to a running device afterwards. The directory is named after the UDID, which is
        known before the device boots.

        On a key this configuration sets, its value wins; other pre-existing keys the runtime shipped are preserved."""
        configuration = getattr(device.platform_device, 'launchd_configuration', None)
        if not configuration:
            return

        directory = SimulatedDeviceManager.launchd_state_path.format(device.udid)
        for name, entries in configuration.items():
            path = host.filesystem.join(directory, name)
            contents = {}
            if host.filesystem.exists(path):
                try:
                    contents = plistlib.loads(host.filesystem.read_binary_file(path))
                except Exception as error:
                    _log.warning(u'Could not read {}, replacing it: {}'.format(path, error))
            contents.update(entries)
            try:
                host.filesystem.maybe_make_directory(directory)
                host.filesystem.write_binary_file(path, plistlib.dumps(contents))
                _log.debug(u'Wrote {} for {} before booting'.format(name, device.udid))
            except Exception as error:
                # Not fatal: the device still boots, just without this configuration.
                _log.warning(u'Could not write {} for {} before booting: {}'.format(name, device.udid, error))

    @staticmethod
    def _continue_slow_boot(device, host, boot_command, error):
        state = device.platform_device.state(force_update=True)
        state_name = SimulatedDevice.NAME_FOR_STATE[state]
        if state in (SimulatedDevice.DeviceState.BOOTING, SimulatedDevice.DeviceState.BOOTED):
            _log.warning(u"simctl boot of '{}' did not finish in time, but the device is {}, so waiting for it to become usable".format(device.udid, state_name))
            return
        if state != SimulatedDevice.DeviceState.SHUT_DOWN:
            _log.error(u"simctl boot of '{}' did not finish in time and the device is {}".format(device.udid, state_name))
            raise error

        _log.warning(u"simctl boot of '{}' did not finish in time and the device is still shut down, retrying".format(device.udid))
        try:
            with hang_diagnostics.watch('Retried simctl boot of {}'.format(device.udid), at=(45,), udid=device.udid), Timeout(seconds=60, patch=False):
                host.executive.run_command(boot_command)
        except (ScriptError, Timeout.Exception) as e:
            state = device.platform_device.state(force_update=True)
            state_name = SimulatedDevice.NAME_FOR_STATE[state]
            if state not in (SimulatedDevice.DeviceState.BOOTING, SimulatedDevice.DeviceState.BOOTED):
                _log.error(u"Retried simctl boot of '{}' failed and the device is {}: {}".format(device.udid, state_name, e.message_with_output(output_limit=None) if isinstance(e, ScriptError) else e))
                raise
            _log.warning(u"Retried simctl boot of '{}' failed, but the device is {}, so waiting for it to become usable".format(device.udid, state_name))

    @staticmethod
    def _boot_device(device, host=None):
        host = host or SystemHost.get_default()

        # FIXME: remove this workaround after rdar://129789675 has been resolved.
        host.executive.run_command(['sh', '-c', "mkdir -m 700 -p " + "~/Library/Developer/CoreSimulator/Devices/" + device.udid + "/data/private/var/db"])

        SimulatedDeviceManager._configure_launchd_before_booting(device, host)

        _log.debug(u"Booting device '{}'".format(device.udid))
        device.platform_device.booted_by_script = True
        boot_command = [SimulatedDeviceManager.xcrun, 'simctl', 'boot', device.udid]
        try:
            with hang_diagnostics.watch('simctl boot of {}'.format(device.udid), at=(20,), udid=device.udid), Timeout(seconds=30, patch=False):
                host.executive.run_command(boot_command)
        except (ScriptError, Timeout.Exception) as e:
            if isinstance(e, ScriptError) and e.exit_code != 255:
                _log.error('Error: ' + e.message_with_output(output_limit=None))
                raise e
            SimulatedDeviceManager._continue_slow_boot(device, host, boot_command, e)
        SimulatedDeviceManager.INITIALIZED_DEVICES.append(device)
        # FIXME: Remove this delay once rdar://77234240 is resolved.
        time.sleep(15)

    @staticmethod
    def device_count_for_type(device_type, host=None, use_booted_simulator=True, **kwargs):
        host = host or SystemHost.get_default()
        if not host.platform.is_mac():
            return 0

        if SimulatedDeviceManager.device_by_filter(lambda device: device.platform_device.is_booted_or_booting(), host=host) and use_booted_simulator:
            filter = lambda device: device.platform_device.is_booted_or_booting() and device.device_type in device_type
            return len(SimulatedDeviceManager.device_by_filter(filter, host=host))

        for name in SimulatedDeviceManager._device_identifier_to_name.values():
            if DeviceType.from_string(name) in device_type:
                return SimulatedDeviceManager.max_supported_simulators(host)
        return 0

    @staticmethod
    def _validate_running_device_against_requests(requests: list[Device], device: Device):
        '''Reduce device requests based on request options.'''
        for request in requests:
            if not request.merge_requests:
                # If multiple devices are requested but only 1 is running, all requests will be fulfilled with the 1 running device.
                continue
            if not request.use_booted_simulator:
                continue
            if request.device_type != device.device_type and not request.allow_incomplete_match:
                continue
            if request.device_type.software_variant != device.device_type.software_variant:
                continue
            requests.remove(request)
        return requests

    @classmethod
    def _find_simulator_ui_app(cls, host):
        """Locates the application belonging to the active Xcode which can display booted simulators.

        Returns a (path, launch arguments, settings for each device, process name, whether to restart a running instance) tuple,
        or None if the active Xcode ships no such application or the active developer directory cannot be determined."""
        try:
            developer_dir = host.executive.run_command(['xcode-select', '--print-path']).rstrip()
        except (OSError, ScriptError) as error:
            _log.warning(u'Could not determine the active developer directory, continuing without a simulator UI: {}'.format(error))
            return None

        for relative_path, arguments, device_settings, process_name, restart_if_running in cls.SIMULATOR_UI_APPS:
            path = host.filesystem.normpath(host.filesystem.join(developer_dir, relative_path))
            if host.filesystem.isdir(path):
                return path, arguments, device_settings, process_name, restart_if_running

        _log.warning(u'No simulator UI application found in {}, continuing without one'.format(developer_dir))
        return None

    @staticmethod
    def _is_process_running(host, process_name):
        return host.executive.run_command(['killall', '-0', process_name], return_exit_code=True) == 0

    @classmethod
    def _stop_simulator_ui_to_relaunch(cls, host):
        found = cls._find_simulator_ui_app(host)
        if not found:
            return
        _, _, _, process_name, restart_if_running = found
        if not restart_if_running or not cls._is_process_running(host, process_name):
            return

        # Kill rather than quit, since quitting Simulator.app shuts down every booted device.
        _log.debug(u'Stopping {} so it is relaunched with its launch arguments'.format(process_name))
        host.executive.run_command(['killall', '-9', process_name], return_exit_code=True)
        deadline = time.time() + cls.SIMULATOR_UI_EXIT_TIMEOUT
        while cls._is_process_running(host, process_name) and time.time() < deadline:
            time.sleep(0.1)

    @classmethod
    def _launch_simulator_ui(cls, host, udids):
        found = cls._find_simulator_ui_app(host)
        if not found:
            return
        path, arguments, device_settings, process_name, _ = found

        if cls._is_process_running(host, process_name):
            _log.debug(u'{} is already running'.format(process_name))
            return

        launch_arguments = list(arguments)
        if device_settings:
            serialized_settings = plistlib.dumps(device_settings).decode('utf-8')
            for udid in udids:
                launch_arguments += [f'-{udid}', serialized_settings]

        command = ['open', '-g', '-a', path]
        if launch_arguments:
            command += ['--args'] + launch_arguments
        if host.executive.run_command(command, return_exit_code=True):
            _log.warning(u'Failed to launch {}, continuing without a simulator UI'.format(path))
            return

        _log.debug(u'Launched {}'.format(path))
        SimulatedDeviceManager._managed_simulator_ui_process = process_name

    @classmethod
    def initialize_devices(cls, requests, host=None, name_base='Managed', simulator_ui=True, timeout=SIMULATOR_BOOT_TIMEOUT, keep_alive=False, udids=None, **kwargs):
        host = host or SystemHost.get_default()
        if SimulatedDeviceManager.INITIALIZED_DEVICES is not None:
            return SimulatedDeviceManager.INITIALIZED_DEVICES

        if not host.platform.is_mac():
            return None

        SimulatedDeviceManager.INITIALIZED_DEVICES = []

        if not keep_alive:
            atexit.register(SimulatedDeviceManager.tear_down)

        # Convert to iterable type
        if not hasattr(requests, '__iter__'):
            requests = [requests]

        # Parse user-specified UDIDs
        udids = udids or []
        if type(udids) is str:
            udids = udids.split(',')

        # A Simulator.app that is running while a device boots resets the device's keyboard, so stop it before booting.
        if simulator_ui:
            cls._stop_simulator_ui_to_relaunch(host)

        # Check for running simulators.
        deferred_booted_devices = []
        for device in cls.available_devices(host):
            matched_request = cls._does_fulfill_request(device, requests, True)
            if matched_request is None:
                continue

            device_is_booted = device.platform_device.is_booted_or_booting()
            if device.platform_device.udid not in udids:
                if device_is_booted:  # Defer booted devices that weren't requested, resorting to non-booted if we still need them later
                    deferred_booted_devices.append((matched_request, device))
            else:
                # For specified UDIDs, either use or boot them immediately
                cls._boot_device(device, host) if not device_is_booted else SimulatedDeviceManager.INITIALIZED_DEVICES.append(device)
                _log.debug(u'Attached to requested simulator {}'.format(device))
                requests.remove(matched_request)
                requests = cls._validate_running_device_against_requests(requests, device)

        # Check for matches among remaining booted simulators.
        if len(deferred_booted_devices) and len(requests):
            for matched_request, device in deferred_booted_devices:
                _log.debug(u'Attached to running simulator {}'.format(device))
                requests.remove(matched_request)
                SimulatedDeviceManager.INITIALIZED_DEVICES.append(device)

                requests = cls._validate_running_device_against_requests(requests, device)
                if not len(requests):
                    break

        if len(requests):
            _log.debug(f'Running{"/specified" if udids else ""} simulators did not satisfy request. Finding matching non-booted ones, and/or creating new ones to satisfy the request.')

        # Check for any other matching simulators that can satisfy the request.
        # If none are found, we create and boot new ones.
        for request in requests:
            device = cls._create_or_find_device_for_request(request, host, name_base)
            assert device is not None

            cls._boot_device(device, host)

        if simulator_ui:
            cls._launch_simulator_ui(host, [device.udid for device in SimulatedDeviceManager.INITIALIZED_DEVICES])

        deadline = time.time() + timeout
        for device in SimulatedDeviceManager.INITIALIZED_DEVICES:
            cls._wait_until_device_is_usable(device, deadline)
            device.set_up_environment_extras()

        return SimulatedDeviceManager.INITIALIZED_DEVICES

    @staticmethod
    @memoized
    def max_supported_simulators(host=None):
        host = host or SystemHost.get_default()
        if not host.platform.is_mac():
            return 0

        try:
            system_process_count_limit = int(host.executive.run_command(['/usr/bin/ulimit', '-u']).strip())
            current_process_count = len(host.executive.run_command(['/bin/ps', 'aux']).strip().split('\n'))
            _log.debug(u'Process limit: {}, current #processes: {}'.format(system_process_count_limit, current_process_count))
        except (ValueError, ScriptError):
            return 0

        max_supported_simulators_for_hardware = min(
            host.executive.cpu_count() // SimulatedDeviceManager.CPU_ESTIMATE_PER_SIMULATOR_INSTANCE,
            host.platform.total_bytes_memory() // SimulatedDeviceManager.MEMORY_ESTIMATE_PER_SIMULATOR_INSTANCE,
            SimulatedDeviceManager.MAX_NUMBER_OF_SIMULATORS,
        )
        max_supported_simulators_locally = (system_process_count_limit - current_process_count) // SimulatedDeviceManager.PROCESS_COUNT_ESTIMATE_PER_SIMULATOR_INSTANCE

        if (max_supported_simulators_locally < max_supported_simulators_for_hardware):
            _log.warn(u'This machine could support {} simulators, but is only configured for {}.'.format(max_supported_simulators_for_hardware, max_supported_simulators_locally))
            _log.warn('Please see <https://trac.webkit.org/wiki/IncreasingKernelLimits>.')

        if max_supported_simulators_locally == 0:
            max_supported_simulators_locally = 1

        return min(max_supported_simulators_locally, max_supported_simulators_for_hardware)

    @staticmethod
    def tear_down(host=None, timeout=SIMULATOR_BOOT_TIMEOUT):
        host = host or SystemHost.get_default()
        if SimulatedDeviceManager._managed_simulator_ui_process:
            host.executive.run_command(['killall', '-9', SimulatedDeviceManager._managed_simulator_ui_process], return_exit_code=True)
            SimulatedDeviceManager._managed_simulator_ui_process = None

        if SimulatedDeviceManager.INITIALIZED_DEVICES is None:
            return

        deadline = time.time() + timeout
        launchd_state_directories = [
            SimulatedDeviceManager.launchd_state_path.format(device.udid)
            for device in SimulatedDeviceManager.INITIALIZED_DEVICES if device
        ]
        while SimulatedDeviceManager.INITIALIZED_DEVICES:
            device = SimulatedDeviceManager.INITIALIZED_DEVICES[0]
            if device is None:
                SimulatedDeviceManager.INITIALIZED_DEVICES.remove(None)
                continue
            device.platform_device._tear_down(deadline - time.time())

        SimulatedDeviceManager.INITIALIZED_DEVICES = None

        for directory in launchd_state_directories:
            host.filesystem.rmtree(directory)

        # If we were managing the simulator, there are some cache files we need to remove
        for directory in host.filesystem.glob('/tmp/com.apple.CoreSimulator.SimDevice.*'):
            host.filesystem.rmtree(directory)
        core_simulator_directory = host.filesystem.expanduser(host.filesystem.join('~', 'Library', 'Developer', 'CoreSimulator'))
        host.filesystem.rmtree(host.filesystem.join(core_simulator_directory, 'Caches'))
        host.filesystem.rmtree(host.filesystem.join(core_simulator_directory, 'Temp'))


class SimulatedDevice(object):
    class DeviceState:
        CREATING = 0
        SHUT_DOWN = 1
        BOOTING = 2
        BOOTED = 3
        SHUTTING_DOWN = 4

    NUM_INSTALL_RETRIES = 5
    LAUNCH_RETRY_DELAYS = (5, 15)
    ELIGIBILITY_BOOST_TIMEOUT = 120
    NAME_FOR_STATE = [
        'CREATING',
        'SHUTDOWN',
        'BOOTING',
        'BOOTED',
        'SHUTTING DOWN',
    ]

    UI_MANAGER_SERVICE = {
        'iOS': 'com.apple.Preferences',
        'watchOS': 'com.apple.NanoSettings',
    }

    def __init__(self, name, udid, host, device_type, build_version, runtime_root):
        assert device_type.software_version

        self.name = name
        self.udid = udid
        self.device_type = device_type
        self.build_version = build_version
        self.runtime_root = runtime_root
        self._state = SimulatedDevice.DeviceState.SHUTTING_DOWN

        self.executive = host.executive
        self.filesystem = host.filesystem
        self.platform = host.platform

        self.launchd_configuration = {
            'disabled.plist': disabled_launchd_jobs(),
        }

        self.environment_extras = []

        if apple_additions():
            self.environment_extras.extend(apple_additions().environment_extras(udid))
            additional = getattr(apple_additions(), 'launchd_configuration', lambda: {})() or {}
            for plist_name, entries in additional.items():
                self.launchd_configuration.setdefault(plist_name, {}).update(entries)

        # Determine tear down behavior
        self.booted_by_script = False
        self.managed_by_script = False

    def write_quiet_logging_preferences(self):
        """Writes the logging preferences `log config` would, so they apply from the device's first boot."""
        directory = self.filesystem.join(self.filesystem.expanduser(SimulatedDeviceManager.simulator_device_path), self.udid, 'data', 'Library', 'Preferences', 'Logging', 'Subsystems')
        try:
            self.filesystem.maybe_make_directory(directory)
            for name, preferences in quiet_logging_preferences().items():
                self.filesystem.write_binary_file(self.filesystem.join(directory, name), plistlib.dumps(preferences))
            _log.debug(u'Wrote the logging configuration for {}'.format(self.udid))
        except OSError as error:
            _log.warning(u'Could not write the logging configuration for {}: {}'.format(self.udid, error))

    def write_keyboard_preferences(self):
        """Makes WebKitTestRunner's keyboard the current one from the device's first boot, keeping the other keys `simctl create` wrote."""
        directory = self.filesystem.join(self.filesystem.expanduser(SimulatedDeviceManager.simulator_device_path), self.udid, 'data', 'Library', 'Preferences')
        try:
            self.filesystem.maybe_make_directory(directory)
            for name, preferences in keyboard_preferences().items():
                path = self.filesystem.join(directory, name)
                contents = plistlib.loads(self.filesystem.read_binary_file(path)) if self.filesystem.exists(path) else {}
                contents.update(preferences)
                self.filesystem.write_binary_file(path, plistlib.dumps(contents))
            _log.debug(u'Wrote the keyboard preferences for {}'.format(self.udid))
        except (OSError, plistlib.InvalidFileException) as error:
            _log.warning(u'Could not write the keyboard preferences for {}: {}'.format(self.udid, error))

    def state(self, force_update=False):
        # Don't allow state to get stale
        if not force_update and time.time() < SimulatedDeviceManager._last_updated_state + 10:
            return self._state

        try:
            SimulatedDeviceManager._last_updated_state = time.time()
            with hang_diagnostics.watch('simctl list', at=(90, 300), udid=self.udid):
                simctl_json = json.loads(self.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'list', '--json'], decode_output=False, return_stderr=False))
            state_map = {}
            for devices in simctl_json['devices'].values():
                for device in devices:
                    if device.get('udid') and device.get('state'):
                        state_map[device.get('udid')] = device.get('state')
            for device in SimulatedDeviceManager.AVAILABLE_DEVICES:
                device.platform_device._state = SimulatedDevice.NAME_FOR_STATE.index(state_map.get(device.platform_device.udid, 'SHUTDOWN').upper())
        except (ValueError, ScriptError):
            _log.error("Failed to decode 'simctl list' json output")
            self._state = SimulatedDevice.DeviceState.SHUTTING_DOWN

        return self._state

    def is_booted_or_booting(self, force_update=False):
        if self.state(force_update=force_update) == SimulatedDevice.DeviceState.BOOTING or self.state() == SimulatedDevice.DeviceState.BOOTED:
            return True
        return False

    def is_usable(self, force_update=False):
        if self.state(force_update=force_update) != SimulatedDevice.DeviceState.BOOTED:
            return False

        service = self.UI_MANAGER_SERVICE.get(self.device_type.software_variant)
        if not service:
            _log.debug(u'{} has no service to check if the device is usable'.format(self.device_type.software_variant))
            return True

        exit_code = 1
        try:
            with Timeout(seconds=30, patch=False):
                exit_code = self.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'launch', self.udid, service], return_exit_code=True)
        except Timeout.Exception:
            _log.error("Exceeded timeout while attempting to launch usability test")
            return False

        time.sleep(.7)

        try:
            with Timeout(seconds=30, patch=False):
                exit_code |= self.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'terminate', self.udid, service], return_exit_code=True)
        except Timeout.Exception:
            _log.error("Exceeded timeout while running simctl terminate, not simulator frames executing")
            return False

        if exit_code == 0:
            return True
        return False

    def _shut_down(self, timeout=30.0):
        deadline = time.time() + timeout

        # Either shutdown is successful, or the device was already shutdown when we attempted to shut it down.
        exit_code = self.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'shutdown', self.udid], return_exit_code=True)
        if exit_code != 0 and self.state() != SimulatedDevice.DeviceState.SHUT_DOWN:
            raise RuntimeError(u'Failed to shutdown {} with exit code {}'.format(self.udid, exit_code))

        while self.state(force_update=True) != SimulatedDevice.DeviceState.SHUT_DOWN:
            time.sleep(.5)
            if time.time() > deadline:
                raise RuntimeError(u'Timed out while waiting for {} to shut down'.format(self.udid))

    def _delete(self, timeout=10.0):
        deadline = time.time() + timeout
        self._shut_down(deadline - time.time())
        _log.debug(u"Removing device '{}'".format(self.name))
        if self.executive.run_command([SimulatedDeviceManager.xcrun, 'simctl', 'delete', self.udid], return_exit_code=True):
            _log.error(u"Failed to remove '{},' error is not fatal, continuing".format(self.name))

        # This will (by design) fail if run more than once on the same SimulatedDevice
        SimulatedDeviceManager.AVAILABLE_DEVICES.remove(self)

    def _tear_down(self, timeout=10.0):
        deadline = time.time() + timeout
        with hang_diagnostics.watch('Tearing down {}'.format(self.udid), at=(90, 300), udid=self.udid):
            if self.booted_by_script:
                self._shut_down(deadline - time.time())
            if self.managed_by_script:
                self._delete(deadline - time.time())

        # One of the INITIALIZED_DEVICES may be None, so we can't just use __eq__
        for device in SimulatedDeviceManager.INITIALIZED_DEVICES:
            if isinstance(device, Device) and device.platform_device == self:
                SimulatedDeviceManager.INITIALIZED_DEVICES.remove(device)

    def install_app(self, app_path, env=None):
        # Even after carousel is running, it takes a few seconds for watchOS to allow installs.
        for i in range(self.NUM_INSTALL_RETRIES):
            # FIXME: remove this workaround when rdar://129789675 has been resolved.
            eligibility_util = os.path.join(os.path.dirname(app_path), "WebKitEligibilityUtil")
            exit_code = self._run_command_with_time_limit(['xcrun', 'simctl', 'spawn', self.udid, eligibility_util], self.ELIGIBILITY_BOOST_TIMEOUT, capture_at=(90,), return_exit_code=True)
            if exit_code is None:
                _log.warning(u'WebKitEligibilityUtil did not finish on {} within {}s, installing anyway'.format(self.udid, self.ELIGIBILITY_BOOST_TIMEOUT))
            else:
                _log.debug(u'WebKitEligibilityUtil returned {}'.format(exit_code))

            with hang_diagnostics.watch('simctl install on {}'.format(self.udid), at=(120, 300), udid=self.udid):
                exit_code = self.executive.run_command(['xcrun', 'simctl', 'install', self.udid, app_path], return_exit_code=True)
            if exit_code == 0:
                return True

            # Return code 18 indicates that the app is not compatible with the current device, which can
            # happen under load and may not occur on retry.
            # Return code 204 indicates that the device is booting, a retry may be successful.
            if exit_code in (18, 204):
                time.sleep(15)
                continue
            return False
        return False

    def _run_command_with_time_limit(self, args, seconds, capture_at=(), **kwargs):
        """Returns what run_command returns, or None if the command did not finish within the given number of seconds."""
        deadline = time.time() + seconds
        try:
            with hang_diagnostics.watch('"{}"'.format(' '.join(args[:5])), at=capture_at, udid=self.udid), Timeout(seconds, patch=False):
                try:
                    result = self.executive.run_command(args, **kwargs)
                except ScriptError:
                    if Timeout.difference():
                        raise
                    return None
                return result if Timeout.difference() else None
        except Timeout.Exception:
            if time.time() < deadline:
                raise
            return None

    # FIXME: Increase timeout for <rdar://problem/31331576>
    def launch_app(self, bundle_id, args, env=None, timeout=600, attempt_timeout=300, before_retry=None):
        env = env or {}
        SIMCTL_ENV_PREFIX = 'SIMCTL_CHILD_'
        environment_to_use = {SIMCTL_ENV_PREFIX + name: value for name, value in env.items() if not name.startswith(SIMCTL_ENV_PREFIX)}
        # A variable passed with the prefix wins over the same variable without it.
        environment_to_use.update({name: value for name, value in env.items() if name.startswith(SIMCTL_ENV_PREFIX)})

        # FIXME: This is a workaround for <rdar://problem/30172453>.
        def _log_debug_error(error):
            _log.debug(error.message_with_output())

        timed_out = RuntimeError(u'Timed out waiting for process to open {} on {}'.format(bundle_id, self.udid))
        with Timeout(timeout, handler=timed_out, patch=False) as budget:

            def remaining_budget():
                # Entering a Timeout once the budget has expired, before its rounded-up alarm fires, would leave that Timeout registered.
                remaining = budget.data.alarm_time - time.time()
                if budget.data.triggered or remaining < 1:
                    raise timed_out
                return remaining

            abandoned_attempts = 0
            while True:
                attempt_start = time.time()
                output = self._run_command_with_time_limit(
                    ['xcrun', 'simctl', 'launch', self.udid, bundle_id] + args,
                    min(attempt_timeout, remaining_budget()),
                    capture_at=(90, 240),
                    env=environment_to_use,
                    error_handler=_log_debug_error,
                    return_stderr=False,
                )
                if output is None:
                    _log.warning(u'simctl launch of {} on {} did not finish after {:.1f}s, terminating it and retrying'.format(bundle_id, self.udid, time.time() - attempt_start))
                    self._run_command_with_time_limit(['xcrun', 'simctl', 'terminate', self.udid, bundle_id], min(30, remaining_budget()), return_exit_code=True)
                    time.sleep(self.LAUNCH_RETRY_DELAYS[min(abandoned_attempts, len(self.LAUNCH_RETRY_DELAYS) - 1)])
                    abandoned_attempts += 1
                else:
                    match = re.match(r'(?P<bundle>[^:]+): (?P<pid>\d+)\n', output)
                    # FIXME: We shouldn't need to check the PID <rdar://problem/31154075>.
                    if match and self.executive.check_running_pid(int(match.group('pid'))):
                        break
                    if match:
                        _log.debug(u'simctl launch reported pid {}, but this process is not running'.format(match.group('pid')))
                    else:
                        _log.debug('simctl launch did not report a pid')
                if before_retry:
                    before_retry()

        if match.group('bundle') != bundle_id:
            raise RuntimeError(u'Failed to find process id for {}: {}'.format(bundle_id, output))
        _log.debug(u'Returning pid {} of launched process'.format(match.group('pid')))
        return int(match.group('pid'))

    def set_up_environment_extras(self):
        if len(self.environment_extras) == 0:
            return
        _log.debug(u'Running extra environment setup commands.')
        for command in self.environment_extras:
            if self._run_command_with_time_limit(command, self.ELIGIBILITY_BOOST_TIMEOUT, capture_at=(90,)) is None:
                _log.warning(u'"{}" did not finish within {}s, continuing'.format(' '.join(command), self.ELIGIBILITY_BOOST_TIMEOUT))

    def __eq__(self, other):
        return self.udid == other.udid

    def __ne__(self, other):
        return not self.__eq__(other)

    def __repr__(self):
        return u'<Device "{name}": {udid}. State: {state}. Type: {type}>'.format(
            name=self.name,
            udid=self.udid,
            state=SimulatedDevice.NAME_FOR_STATE[self.state()],
            type=self.device_type)
