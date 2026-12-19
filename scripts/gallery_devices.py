"""Device selection shared by the Gallery deployment backends."""
from dataclasses import dataclass


@dataclass(frozen=True)
class Device:
    id: str
    name: str
    problem: str = ''
    udid: str = ''


def select(devices, requested, target):
    """Never redirect an explicit request to a different device."""
    if requested:
        matches = [d for d in devices if requested in (d.id, d.udid)]
        if not matches:
            matches = [d for d in devices if d.name == requested]
    else:
        matches = [d for d in devices if not d.problem]
    if len(matches) == 1:
        device = matches[0]
        if device.problem:
            raise ValueError(f'{device.name}: {device.problem}')
        return device
    if not devices:
        if target == 'android':
            hint = ('Connect an unlocked phone with a data cable. Enable USB debugging in '
                    'Developer options and authorize the computer, or start an ARM64 emulator.')
        elif target.endswith('-simulator'):
            hint = 'Open Simulator and boot a matching device with File > Open Simulator.'
        else:
            from gallery_apple import PAIR
            hint = PAIR
        raise ValueError(f'No {target} devices detected. {hint}')
    if not matches and not requested:
        raise ValueError('\n'.join(f'{d.name}: {d.problem}' for d in devices))
    reason = f'No match for {requested!r}.' if not matches else 'More than one matching device.'
    raise ValueError(f'{reason} Choose a device with --device ID.\n{listing(devices)}')


def listing(devices):
    return '\n'.join(f'  {d.id}  {d.name}  {d.problem or "available"}' for d in devices)
