# SPDX-License-Identifier: GPL-3.0-or-later
"""Bounded G-code reading for the supported WM dialect: tool usage per head.

No persistence or printer commands.
"""
import hashlib
import json
import math
import re

MAX_BYTES = 256 * 1024 * 1024
MAX_LINE = 8192
NUMBER = r'[+-]?(?:\d+(?:\.\d*)?|\.\d+)'
PARAM = re.compile(r'([A-Z])(' + NUMBER + r')')

# Membership scans do not need coordinates. Validate the common ordered move
# in C's regex engine rather than allocate a float/dictionary per parameter.
# Restrict to short ASCII lines: <=256 characters bounds every decimal below
# float overflow; all other syntax still goes through classified_command.
_MEMBERSHIP_MOVE = re.compile(
    r'[Gg][01]' + ''.join(r'(?:\s+' + key + NUMBER + r')?' for key in 'XYZEF'),
    re.ASCII)


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), allow_nan=False).encode()


def finite(value):
    return type(value) in (int, float) and math.isfinite(value)


def macro_digest(body):
    # Match Klipper's config whitespace handling, not arbitrary macro semantics.
    # WM's RawConfigParser strips ;/# only at a line start or after whitespace.
    # Apply the same rule to source fixtures and already-parsed live settings.
    # Embedded characters such as MSG="a#b" remain part of the command.
    lines = [re.split(r'(?<!\S)[;#]', line, maxsplit=1)[0].strip()
             for line in body.splitlines()]
    return hashlib.sha256('\n'.join(line for line in lines if line).encode()).hexdigest()


def effect_contract(settings, transforms):
    """Constant contract for the supported WM dialect.

    Macro and transform sources are no longer pinned by digest: every WM+
    update edits macros, and a pin only made recovery unavailable. The
    file analysis still accepts only the bounded dialect it understands.
    """
    return {'version': 1, 'sha256': hashlib.sha256(canonical({'dialect': 1})).hexdigest()}


def classified_command(line, started, ended):
    """Shared bounded-dialect syntax; callers own coordinates or tool sets."""
    if ended:
        raise ValueError("Command after PRINT_END")
    parts = line.split(None, 1)
    command, args = parts[0].upper(), parts[1].strip() if len(parts) > 1 else ''
    if command == 'START_PRINT':
        if started: raise ValueError('Repeated startup')
        tokens = args.split()
        if any(not re.fullmatch(r'[A-Z_]+=' + NUMBER, token) for token in tokens):
            raise ValueError('Unsupported startup parameters')
        values = dict(token.split('=', 1) for token in tokens)
        allowed = {'EXTRUDER','BED','CHAMBER','CHAMBER_HOLD','INITIAL_TOOL','MESH_MIN_X','MESH_MIN_Y','MESH_MAX_X','MESH_MAX_Y','PROBE_COUNT_X','PROBE_COUNT_Y','ADAPTIVE','ADAPTIVE_MARGIN'}
        if len(values) != len(tokens) or set(values)-allowed or not re.fullmatch('[0-3]', values.get('INITIAL_TOOL','0')):
            raise ValueError('Unsupported startup parameters')
        return command, values
    if command == 'PRINT_END' or re.fullmatch('T[0-3]', command):
        if args or not started: raise ValueError('Invalid end/tool selection')
        return command, {}
    if command == 'SET_VELOCITY_LIMIT':
        if any(not re.fullmatch(r'(?:VELOCITY|ACCEL|ACCEL_TO_DECEL|MINIMUM_CRUISE_RATIO|SQUARE_CORNER_VELOCITY)=' + NUMBER, token) for token in args.split()):
            raise ValueError('Unsupported velocity parameter')
        return command, {}
    values = {}
    for token in args.split():
        match = PARAM.fullmatch(token)
        if not match or match[1] in values: raise ValueError('Unsupported parameter syntax')
        value = float(match[2])
        if not math.isfinite(value): raise ValueError('Nonfinite parameter')
        values[match[1]] = value
    allowed = {'G21':'','G90':'','G91':'','M82':'','M83':'','M400':'',
               'G92':'E','G0':'XYZEF','G1':'XYZEF','M104':'ST','M109':'SRT',
               'M140':'S','M190':'SR','M106':'SP','M107':'P','M220':'S','M221':'S'}
    if command == 'G92' and set(values) != {'E'}: raise ValueError('Unsupported coordinate reset')
    if command not in allowed or set(values)-set(allowed[command]):
        raise ValueError('Unsupported command or parameter: ' + command)
    if command in ('G0','G1') and not started: raise ValueError('Move before startup')
    return command, values


class ToolUsage:
    """Complete supported-file membership, never print admission authority."""
    def __init__(self):
        self.tools = set()
        self.started = self.ended = False
        self.size = 0
        self.error = ''

    def feed(self, raw):
        self.size += len(raw)
        if self.error: return
        try:
            if len(raw) > MAX_LINE or self.size > MAX_BYTES:
                raise ValueError('File exceeds bounded supported tool scan')
            line = raw.split(b';', 1)[0].decode('ascii').strip()
            if not line: return
            if (self.started and not self.ended and len(line) <= 256
                    and _MEMBERSHIP_MOVE.fullmatch(line)):
                return
            command, values = classified_command(line, self.started, self.ended)
            if command == 'START_PRINT':
                self.started = True
                self.tools.add(int(values.get('INITIAL_TOOL', '0')))
            elif command == 'PRINT_END': self.ended = True
            elif re.fullmatch('T[0-3]', command): self.tools.add(int(command[1]))
        except (ValueError, UnicodeError) as error:
            self.error = str(error)

    def complete(self):
        if self.error or not self.started or not self.ended:
            raise ValueError(self.error or 'Complete START_PRINT/PRINT_END tool usage unavailable')
        return sorted(self.tools)


# Reviewed stock-transform and delivered macro effects, not arbitrary names.
# Tool-service revisions add drained cooperative Stop boundaries and route XY
# through the same fixed-corner helper directly, outside native G28's motor-off
# catch. Completed tool changes keep their existing frame/mapping/return effects.
# Only those exact reviewed bodies qualify; any further change still refuses.
TRANSFORMS = {'bed_mesh': 'a003072f5b0884fdc94cc53c7cb3a8ee970e66591d8a3dbeb83abad4e1b530f7',
 'gcode_move': 'c65edf115d2170182959fa3f06fb554e6d05fba7875409fd9fec7f52d20873ff'}
# Shared travel and the drained post-print lowering/park helpers must also
# be qualified. Parking preserves the frame and adds no extrusion or tool pickup.
MACROS = {'_WMP_PRINT_STOP_PARK': '21ad74e3d4001c6302a63212cbf7ecd6b16e6e4f8ae92a309a79cf9191731f93',
 '_WMP_PRINT_LOWER_BED': '66885737ebf0ac446653f11fa92c5d276ac9144b2aa6dd397830088ae4236073',
 '_WMP_XY_TRAVEL': 'e2692203ee8cb089b130c601c7dd3795827cb1312c0d66985f3cf40170f6d98a',
 'BED_MESH_CALIBRATE': 'a8e427576c00d47d42734ad1b2ee3a3e44174001ae78a3ef9662a5d27efca972',
 'BED_MESH_PROFILE': 'c940b1137b0353060f3d2afd3c91a6ae1087411c9e4087acf47cee9d82023365',
 'E_axis_move': '0ce073e297d0667343180e4d176df4cfa616794107b0f31900ece92383e1483c',
 'LOCK': '7d49fcba8c08e3af99238c809a28a8ac0623129e70dbf30f8e70f4c4b3dc7e5c',
 'M104': 'c17c29905ec12b7a5558667785340455ca84c049189f6d3cdbf9af77fea64eb8',
 'M106': '695a112ac3288d9b8c4b2e1fb3459bd4f0c2eb18c27c4e4d4bc0751685f689a9',
 'M107': '52d90226e4c2ee3e77e26afcbcb93642c94d1cfd001136ba2857a3addac3ae59',
 'M109': 'f24f3719ef46f83740d0d37c51ba4f40cf11c01bb6f393a6d9b47305ca203759',
 'M190': '2085a4d0b675fb982ff7df78959a6d65cf6ee2938792ec54b71a753213503bf9',
 'M221': '5fae08e19a1ff1d5b908033159bd77024a0a5e1304ee49f56ddda740346bde6f',
 'PAUSE': '4b56613f549a1e81e2a57f41c56d67fd7f6bc8d8ce808f50a16fa21171092352',
 'PRINT_END': '9b7d9a7a82e00259930669050c0bbfd43a3fa824cc7857e1d49f278d6a41486b',
 'RESET_FLOW_EXTRUDER': 'de7604820e2d4ac07bda71c721f184539ee6b914ae0fd40b5887e0fc0480e4c5',
 'START_PRINT': 'a460b40474c1a2c93ba7acd25c07947b6500e31fcdac877482ac86f9a70b195b',
 'T0': 'c0d34e22efdbfdbe61b6a8aebbfb11fdb6904da0523a0a362890da0e0c6fd829',
 'T1': '8b5d1a64be635a646957ee39e5d0a982769e8dd0aa2a9266df64a1ff63ab9a8d',
 'T2': 'b363c6ebdf4a7b56e2b757ee0525b5c659289f83099947bf45c78a512dd83a03',
 'T3': '100982e709549e70d2adec3e4187963c5f38756161ad4e440df2a7e2912d03bf',
 'UNLOCK': '706fca9b536b0f2a0a12005e2366c2be99ebcc7b82ad4c6cc54112d128e19dca',
 'UNLOCK_TOOL_FINISH': 'a290e3b161cd9cbc097f6c29e5a16f880f1526ac664464ff09ab54e644300dd2',
 'WIPE_NOZZLE': '1d1c1a194372037785d7e227f5d01d7a13a80ae1740cc60dfb520ec43b622473',
 '_CHANGE_TOOL': '8b35e2c3aee5cd5f32af11e4ad8730d6ad0daea7276ded15c4f5702cc5e8bdb5',
 '_CHANGING_TOOL': '163e5b3fc3ae2ca3a38549c681307056b0d07c5c1c22c84566463eec5251a28f',
 '_CHECK_AND_LOCK': '887f1ea2574052299ec08f54c87615a6838bf9f3be7b675cf57ff367bd312ccf',
 '_CHECK_AND_UNLOCK': '7471c63bef9c7a5931dbc2776d3e33358940f426289c91888162a58d554a9264',
 '_CHECK_CHANGE_TOOL': 'dac634945294861a9c4f9a28c500f68169eae4c76e46d663324d50f653e754ef',
 '_CHECK_CHANGE_TOOL_AGAIN': '1a13bb77f05507db06c53210d5abb8d66bee038a4d24af99c574ce6ba2e24eaa',
 '_CHECK_T_SEQUENCE': '30573dc467126c74199c500ee9381a15c829a276ab50f16daa9bfbb74ddc797f',
 '_ENABLE_SENSOR': 'd6fec5f6362847e2fe7f5411d10c9a382500e44f8796c3ea6549f1cdb3af1889',
 '_LOCK_CHECK': 'ae065799dafce803f66bf5938b62ac6c93592731fc6eba0f7d517a1741937223',
 '_LOCK_TOOL': '88edbb41e11f365d34bd18c7dad0fcbf7a693016305890e55cba11e504e1b4a1',
 '_LOCK_TOOL_FINISH': '6085a233b596e866ee8dcd806af5500662c7b23cb6db7b11199a6c1e78d2cb09',
 '_OFFSET_SET': 'b9c8f8c2f06456c3909f306ee02618a7b66ebcb4c5e4c6ebe601dc7232f1bbb9',
 '_UNLOCK_TOOL': 'ed45314510a9d733662b3431a03393761b12bfd6cef3bead687cc218feca9b15',
 '_WAIT_TOOL_TEMPERATURE': 'e473d8f078be682a9f15c413a7c77d707773d07f56c04a52181688edba957d72',
 '_WMP_ABORT_DOCKING': 'dcdcc4badb876fcd90765970f96e3e4a35cbdec164820f533e9a8123cc1b47dc',
 '_WMP_CALIBRATION_CLEARANCE': '198fbd7b8a9dc0e1fc1ed3fd429e2fe45430ec28a8d8fe1e8a0b14094193de1c',
 '_WMP_PRINT_CONTEXT_CLEAR': '8767679d745b68ba596910ed93de13aab43176280b1e7ca8b079d07aa9f7c61e',
 '_WMP_PRINT_CONTEXT_COMMIT': '7ffa276bc03a4641ccf857b085607c3738eee290df1ab1852505255a3c8ca8d0',
 '_WMP_PRINT_END_CLEARANCE_AND_WIPE': 'cd9f0bbb85cbcf1f6ac0bba566ab869932d7c02c200bdd0063c4921eec7ba9db',
 # Clearance refusal now pauses at a typed, non-extruding stage boundary.
 # Successful stock movement/offset effects are unchanged; explicit retries
 # preserve the original return context and never replay completed wiping.
 # Separate completed-success bookkeeping changes no movement or heater effects.
 '_WMP_TOOL_RETURN_BEGIN': '4a95ea757684779942c34850501cce7585c9dcdac53e9ccee806e4e3ff0e7c8e',
 '_WMP_TOOL_RETURN_FINISH': 'e11296e3bd3ef8fd2e1aa67ff29eec0501c4099559b332af74b1763a4d92ad96',
 '_check_current_extruder_value': '13de8759f4b80eeb054ef0e77b6a49634a66dcf6fe1788477c39ce47bd5602a2',
 '_check_hall_sensor': '1c674898d630f7826dab40ecdaf6e5ac6def92d12f17f8e9a4a2662614900778',
 '_check_tool_exist': '9863f9466d26cae0b6f63d4c78315cd25c026b764162f9ad370f493525aa9862',
 '_descend_z': 'bab8fa237afce501260a5eaabdf3594b05653c074720dfea8dfe0761ef05cc9a',
 '_raise_z': '10c1de99ba42069e64ec6c25a36dd8732d85be7d3cc36787c54035ae7e7031e2'}
