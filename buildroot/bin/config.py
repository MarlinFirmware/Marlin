"""
config.py - Helper functions for config manipulation

Make sure both copies always match:
 - buildroot/bin/config.py
 - buildroot/share/PlatformIO/scripts/config.py
"""

import re, os

FILES = ('Marlin/Configuration.h', 'Marlin/Configuration_adv.h')

def resolve(base=None):
    """
    Return config FILES as absolute paths.

    With --base <dir>: try flat layout first (Configurations repo:
    <dir>/Configuration.h), then fall back to <dir>/Marlin/Configuration.h.

    Without --base: resolve the default FILES relative to $MARLIN_REPO.
    """
    if base:
        flat = tuple(os.path.join(base, f) for f in ('Configuration.h', 'Configuration_adv.h'))
        deep = tuple(os.path.join(base, 'Marlin', f) for f in FILES)
        available = tuple(f for f in flat if os.path.exists(f))
        if not available:
            available = tuple(f for f in deep if os.path.exists(f))
        if available:
            return available
        return flat
    else:
        marlin = os.environ.get('MARLIN_REPO', '')
        if marlin:
            return tuple(os.path.join(marlin, f) for f in FILES)
        return FILES


def pop_and_resolve_base_arg(args):
    base = None
    if '--base' in args:
        idx = args.index('--base')
        if idx + 1 < len(args):
            base = args.pop(idx + 1)
            args.pop(idx)

    return resolve(base)


def set(file_path, define_name, value):
    """
    Replaces a define in a file with a new value.
    Returns True if the define was found and replaced, False otherwise.
    """
    # Read the contents of the file
    with open(file_path, 'r', encoding='utf-8') as f:
        content = f.readlines()

    modified = False
    for i in range(len(content)):
        # Regex to match the desired pattern
        match = re.match(r'^(\s*)(/*)(\s*)(#define\s+{})\s+(.*?)\s*(//.*)?$'.format(re.escape(define_name)), content[i])
        if match:
            modified = True
            comm = '' if match[6] is None else ' ' + match[6]
            oldval = '' if match[5] is None else match[5]
            if match[2] or value != oldval:
                content[i] = f"{match[1]}{match[3]}{match[4]} {value} // {match[5]}{comm}\n"

    # Write the modified content back to the file only if changes were made
    if modified:
        with open(file_path, 'w', encoding='utf-8', newline='') as f:
            f.writelines(content)
            return True

    return False


def add(file_path, define_name, value=""):
    """
    Insert a define on the first blank line in a file.
    """
    with open(file_path, 'r', encoding='utf-8') as f:
        content = f.readlines()

    # Prepend a space to the value if it's not empty
    if value != "":
        value = " " + value

    # Find the first blank line to insert the new define
    for i in range(len(content)):
        if content[i].strip() == '':
            # Insert the define at the first blank line
            content.insert(i, f"#define {define_name}{value}\n")
            break
    else:
        # If no blank line is found, append to the end
        content.append(f"#define {define_name}{value}\n")

    with open(file_path, 'w', encoding='utf-8', newline='') as f:
        f.writelines(content)


def enable(file_path, define_name, enable=True):
    """
    Uncomment or comment the named defines in the given file path.
    Returns True if the define was found, False otherwise.
    """
    # Read the contents of the file
    with open(file_path, 'r', encoding='utf-8') as f:
        content = f.readlines()

    # Prepare the regex
    regex = re.compile(r'^(\s*)(/*)(\s*)(#define\s+{}\b.*?)(\s*//.*)?$'.format(re.escape(define_name)))

    # Find the define in the file and uncomment or comment it
    found = False
    modified = False
    for i in range(len(content)):
        match = regex.match(content[i])
        if not match: continue
        found = True
        if enable:
            if match[2]:
                modified = True
                comment = '' if match[5] is None else '  ' + match[5]
                content[i] = f"{match[1]}{match[3]}{match[4]}{comment}\n"
        else:
            if not match[2]:
                modified = True
                comment = '' if match[5] is None else match[5]
                if comment.startswith('  '): comment = comment[2:]
                content[i] = f"{match[1]}//{match[3]}{match[4]}{comment}\n"
        break

    # Write the modified content back to the file only if changes were made
    if modified:
        with open(file_path, 'w', encoding='utf-8', newline='') as f:
            f.writelines(content)

    return found


def get(file_path, define_name):
    '''
    Return the value of an enabled define in a file, or None if not found.
    '''
    with open(file_path, 'r', encoding='utf-8') as f:
        for line in f:
            match = re.match(r'^\s*#define\s+{}\s+(\S+)'.format(re.escape(define_name)), line)
            if match: return match[1]
    return None


def display_value(name):
    '''
    Return the LCD_CONTROLLER value for a display name listed in displays.h
    (e.g., 'VIKI2' => 'LCD_VIKI2'), or None if it isn't a display.
    '''
    # SAV_3DGLCD is now two displays, named for the OLED controller. SSD1306 was its default.
    if name == 'SAV_3DGLCD': name = 'SAV_3DGLCD_SSD1306'

    # Look in MARLIN_REPO or the current folder, then in the repo this script is part of
    tail = os.path.join('Marlin', 'src', 'core', 'displays.h')
    here = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    for path in (os.path.join(os.environ.get('MARLIN_REPO', ''), tail), os.path.join(here, tail)):
        if os.path.exists(path):
            with open(path, 'r', encoding='utf-8') as f:
                if re.search(r'^#define\s+LCD_{}\s'.format(re.escape(name)), f.read(), re.M):
                    return 'LCD_' + name
            break
    return None
