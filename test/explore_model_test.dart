import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/explore_model.dart';
import 'package:flutter_test/flutter_test.dart';

EngineControlsState _twoStroke({
  double angle = 78,
  double exhaust = 95,
  double transfer = 118,
  int cylinders = 1,
  int focus = 0,
  double? focusedAngle,
}) => EngineControlsState.fromMap({
  'engineId': 1,
  'cylinders': cylinders,
  'focusCylinder': focus,
  'configCylinders': cylinders,
  'configExhaustTiming': exhaust,
  'configTransferTiming': transfer,
  'angleDeg': angle,
  if (focusedAngle != null) 'focusedAngleDeg': focusedAngle,
});

EngineControlsState _fourStroke(double angle) =>
    EngineControlsState.fromMap({'engineId': 0, 'angleDeg': angle});

void main() {
  test('partInfo names, roles and fallbacks match each engine', () {
    final two = _twoStroke();
    final four = _fourStroke(0);
    expect(partInfo(two).map((e) => e.name).toList(),
        ['Crank', 'Rod', 'Piston', 'Housing', 'Reed', 'Ports', 'Gas']);
    expect(partInfo(four).map((e) => e.name).toList(),
        ['Crank', 'Rod', 'Piston', 'Housing', 'Valvetrain', 'Gears', 'Gas']);
    expect(two.partLabels, ['Crank', 'Rod', 'Piston', 'Housing', 'Reed', 'Ports', 'Gas']);
    expect(four.partLabels, ['Crank', 'Rod', 'Piston', 'Housing', 'Valvetrain', 'Gears', 'Gas']);
    expect(partInfo(two).first.role, contains('360°/N'));
    expect(partInfo(two).last.role, contains('Not 3D CFD'));
    expect(partInfo(four).last.role, contains('Not 3D CFD'));
    for (final info in [...partInfo(two), ...partInfo(four)]) {
      expect(info.role.trim(), isNotEmpty);
    }
    expect(partName(two, 4), 'Reed');
    expect(partRole(two, 4), contains('crankcase pressure'));
    expect(partName(two, -1), 'Part');
    expect(partName(two, 7), 'Part');
    expect(partName(four, 99), 'Part');
    expect(partRole(two, -1), '');
    expect(partRole(four, 7), '');
  });

  test('partCameraPreset frames each part without touching state', () {
    final two = _twoStroke();
    final four = _fourStroke(0);
    expect([for (var i = 0; i < 7; i++) partCameraPreset(two, i)], [2, 1, 1, 0, 3, 4, 1]);
    expect([for (var i = 0; i < 7; i++) partCameraPreset(four, i)], [2, 1, 1, 0, 3, 4, 0]);
    expect(partCameraPreset(two, 99), 0);
    expect(partCameraPreset(four, -3), 0);
  });

  test('stock two-stroke guidance follows real port timings at 78 degrees', () {
    final s = _twoStroke(angle: 78);
    final g = guidanceFor(s);
    expect(g.phase, 'Power stroke');
    expect(g.detail, contains('exhaust port is still covered'));
    expect(g.nextLabel, 'Exhaust opens at 95°');
    expect(g.targetAngle, 95);
    expect(g.stepLabel, 'Step to exhaust opening →');

    final blowdown = guidanceFor(_twoStroke(angle: 95.1));
    expect(blowdown.phase, 'Exhaust blowdown');
    expect(blowdown.nextLabel, 'Transfer opens at 118°');
    expect(blowdown.targetAngle, 118);
    expect(blowdown.stepLabel, 'Step to transfer opening →');

    final transfer = guidanceFor(_twoStroke(angle: 120));
    expect(transfer.phase, 'Transfer / scavenging');
    expect(transfer.nextLabel, 'Transfer closes at 242°');
    expect(transfer.targetAngle, 242);
    expect(transfer.stepLabel, 'Step to transfer closure →');

    final exhaustOnly = guidanceFor(_twoStroke(angle: 245));
    expect(exhaustOnly.phase, 'Exhaust only');
    expect(exhaustOnly.nextLabel, 'Exhaust closes at 265°');
    expect(exhaustOnly.targetAngle, 265);
    expect(exhaustOnly.stepLabel, 'Step to exhaust closure →');

    final compression = guidanceFor(_twoStroke(angle: 270));
    expect(compression.phase, 'Compression');
    expect(compression.nextLabel, 'TDC and spark at 360°');
    expect(compression.targetAngle, 360);
    expect(compression.stepLabel, 'Step to TDC →');
  });

  test('guidance uses focused local angle for multi-cylinder engines', () {
    final twin = _twoStroke(angle: 78, cylinders: 2, focus: 1, focusedAngle: 258);
    final g = guidanceFor(twin);
    expect(twin.focusedAngle, 258);
    expect(g.phase, 'Exhaust only');
    expect(g.nextLabel, 'Exhaust closes at 265°');
    expect(g.targetAngle, 265);

    final fallback = _twoStroke(angle: 78, cylinders: 2, focus: 1);
    expect(fallback.focusedAngleDeg, 258);
    expect(guidanceFor(fallback).phase, 'Exhaust only');
  });

  test('custom geometry derives events and clamps the port gap', () {
    final custom = _twoStroke(exhaust: 100, transfer: 124);
    final atStart = guidanceFor(custom);
    expect(atStart.nextLabel, 'Exhaust opens at 100°');
    expect(atStart.targetAngle, 100);
    expect(guidanceFor(_twoStroke(exhaust: 100, transfer: 124, angle: 101)).nextLabel,
        'Transfer opens at 124°');
    expect(guidanceFor(_twoStroke(exhaust: 100, transfer: 124, angle: 200)).nextLabel,
        'Transfer closes at 236°');
    expect(guidanceFor(_twoStroke(exhaust: 100, transfer: 124, angle: 250)).nextLabel,
        'Exhaust closes at 260°');

    // Invalid timings clamp: exhaust to 112, transfer to at least exhaust + 12.
    final clamped = guidanceFor(_twoStroke(exhaust: 130, transfer: 90));
    expect(clamped.nextLabel, 'Exhaust opens at 112°');
    expect(clamped.targetAngle, 112);
    expect(guidanceFor(_twoStroke(exhaust: 112, transfer: 100, angle: 113)).nextLabel,
        'Transfer opens at 124°');

    // Fractional timings keep a single decimal in labels.
    final fractional = guidanceFor(_twoStroke(exhaust: 95.5, transfer: 118.5));
    expect(fractional.nextLabel, 'Exhaust opens at 95.5°');
    expect(fractional.targetAngle, 95.5);
  });

  test('four-stroke guidance covers both crank revolutions', () {
    final cases = <double, List<Object>>{
      0: ['Power stroke', 'BDC at 180°', 180.0, 'Step to BDC →'],
      179: ['Power stroke', 'BDC at 180°', 180.0, 'Step to BDC →'],
      180: ['Exhaust stroke', 'TDC at 360°', 360.0, 'Step to TDC →'],
      359: ['Exhaust stroke', 'TDC at 360°', 360.0, 'Step to TDC →'],
      360: ['Intake stroke', 'BDC at 540°', 540.0, 'Step to BDC →'],
      539: ['Intake stroke', 'BDC at 540°', 540.0, 'Step to BDC →'],
      540: ['Compression stroke', 'TDC at 720°', 720.0, 'Step to TDC →'],
      719: ['Compression stroke', 'TDC at 720°', 720.0, 'Step to TDC →'],
      720: ['Compression stroke', 'TDC at 720°', 720.0, 'Step to TDC →'],
    };
    cases.forEach((angle, expected) {
      final g = guidanceFor(_fourStroke(angle));
      expect(g.phase, expected[0], reason: '$angle°');
      expect(g.nextLabel, expected[1], reason: '$angle°');
      expect(g.targetAngle, expected[2], reason: '$angle°');
      expect(g.stepLabel, expected[3], reason: '$angle°');
      expect(g.detail.trim(), isNotEmpty);
    });
    // Out-of-range angles clamp into the cycle rather than inventing events.
    expect(guidanceFor(_fourStroke(-40)).phase, 'Power stroke');
    expect(guidanceFor(_fourStroke(9000)).phase, 'Compression stroke');
    expect(guidanceFor(_fourStroke(double.nan)).phase, 'Power stroke');
    final twoNa = _twoStroke(angle: double.nan);
    expect(guidanceFor(twoNa).phase, 'Power stroke');
  });
}
