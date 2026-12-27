import 'dart:math' as math;

import 'engine_state.dart';

/// Short, physical explanation for one part group. No invented measurements.
List<({String name, String role})> partInfo(EngineControlsState state) {
  if (state.isTwoStroke) {
    return const [
      (name: 'Crank', role: 'Crank webs, pin and journals. One crank train per cylinder shares a single shaft; even firing every 360°/N.'),
      (name: 'Rod', role: 'Connects the crankpin to the wrist pin and turns the piston’s straight motion into shaft rotation.'),
      (name: 'Piston', role: 'Sliding plug that seals the bore, takes gas pressure on the crown and uncovers the ports with its skirt.'),
      (name: 'Housing', role: 'Barrel, head and sealed crankcase casting. Ports, bearings and cooling sit in the metal around the moving parts.'),
      (name: 'Reed', role: 'One-way petals that open when crankcase pressure drops below intake pressure and close on return flow.'),
      (name: 'Ports', role: 'Exhaust and transfer windows cut into the barrel, and the expansion chamber beyond the exhaust stub. The descending piston skirt uncovers the ports at the fitted timings.'),
      (name: 'Gas', role: 'Single-zone model of crankcase charge and cylinder gas: induction, transfer, combustion and exhaust. Not 3D CFD.'),
    ];
  }
  return const [
    (name: 'Crank', role: 'Crankshaft and webs. Gas pressure on the piston becomes shaft torque; inertia carries idle strokes.'),
    (name: 'Rod', role: 'Connects the crankpin to the wrist pin and turns straight piston travel into rotation.'),
    (name: 'Piston', role: 'Sliding plug that seals the bore and transfers gas pressure to the rod.'),
    (name: 'Housing', role: 'Cylinder, head and crankcase casting that locates the gas path, bearings and cooling.'),
    (name: 'Valvetrain', role: 'Cam lobes, followers, valves and springs. The cam times intake and exhaust against the crankshaft.'),
    (name: 'Gears', role: 'Timing drive. It runs the camshaft at half crankshaft speed on a four-stroke and also drives the ignition.'),
    (name: 'Gas', role: 'Single-zone model of intake charge, combustion heat release and exhaust gas. Not 3D CFD.'),
  ];
}

String partName(EngineControlsState state, int part) {
  final info = partInfo(state);
  return part >= 0 && part < info.length ? info[part].name : 'Part';
}

String partRole(EngineControlsState state, int part) {
  final info = partInfo(state);
  return part >= 0 && part < info.length ? info[part].role : '';
}

/// Camera preset that frames a part group without changing engine state.
int partCameraPreset(EngineControlsState state, int part) {
  if (state.isTwoStroke) {
    return switch (part) {
      0 => 2, // Crankcase
      4 => 3, // Reed
      5 => 4, // Ports
      1 || 2 || 6 => 1, // Chamber
      _ => 0,
    };
  }
  return switch (part) {
    0 => 2, // Crank
    5 => 4, // Timing
    4 => 3, // Valvetrain
    1 || 2 => 1, // Chamber
    _ => 0,
  };
}

class CycleGuidance {
  const CycleGuidance({
    required this.phase,
    required this.detail,
    required this.nextLabel,
    required this.targetAngle,
    required this.stepLabel,
  });

  final String phase, detail, nextLabel, stepLabel;
  final double targetAngle;
}

/// Derive the current phase and the next real port or piston event from the
/// fitted geometry and the focused cylinder's local angle.
CycleGuidance guidanceFor(EngineControlsState s) {
  if (s.isTwoStroke) {
    final ex = s.configExhaustTiming.clamp(configExhaustMin, configExhaustMax).toDouble();
    final tr = s.configTransferTiming
        .clamp(math.max(configTransferMin, ex + configMinPortGap).toDouble(), configTransferMax)
        .toDouble();
    final tc = 360 - tr;
    final ec = 360 - ex;
    final raw = s.focusedAngle.clamp(0.0, 360.0).toDouble();
    if (raw < ex) {
      return CycleGuidance(
        phase: 'Power stroke',
        detail: 'Burning charge pushes the piston down. The exhaust port is still covered by the skirt.',
        nextLabel: 'Exhaust opens at ${_deg(ex)}°',
        targetAngle: ex,
        stepLabel: 'Step to exhaust opening →',
      );
    }
    if (raw < tr) {
      return CycleGuidance(
        phase: 'Exhaust blowdown',
        detail: 'The exhaust port is open and cylinder pressure falls toward crankcase pressure. Transfer is still closed.',
        nextLabel: 'Transfer opens at ${_deg(tr)}°',
        targetAngle: tr,
        stepLabel: 'Step to transfer opening →',
      );
    }
    if (raw < tc) {
      return CycleGuidance(
        phase: 'Transfer / scavenging',
        detail: 'Transfer and exhaust are both open. Fresh charge from the crankcase sweeps the cylinder.',
        nextLabel: 'Transfer closes at ${_deg(tc)}°',
        targetAngle: tc,
        stepLabel: 'Step to transfer closure →',
      );
    }
    if (raw < ec) {
      return CycleGuidance(
        phase: 'Exhaust only',
        detail: 'Transfer has closed and fresh charge is trapped. The rising piston finishes exhausting through the open port.',
        nextLabel: 'Exhaust closes at ${_deg(ec)}°',
        targetAngle: ec,
        stepLabel: 'Step to exhaust closure →',
      );
    }
    return CycleGuidance(
      phase: 'Compression',
      detail: 'Both ports are covered by the piston skirt. The charge is compressed toward top dead centre.',
      nextLabel: 'TDC and spark at 360°',
      targetAngle: 360,
      stepLabel: 'Step to TDC →',
    );
  }
  final a = s.angleDeg.clamp(0.0, 720.0).toDouble();
  if (a < 180) {
    return CycleGuidance(
      phase: 'Power stroke',
      detail: 'Intake and exhaust valves are closed. Expanding gas pushes the piston down toward bottom dead centre.',
      nextLabel: 'BDC at 180°',
      targetAngle: 180,
      stepLabel: 'Step to BDC →',
    );
  }
  if (a < 360) {
    return CycleGuidance(
      phase: 'Exhaust stroke',
      detail: 'The rising piston pushes burnt gas out through the open exhaust valve.',
      nextLabel: 'TDC at 360°',
      targetAngle: 360,
      stepLabel: 'Step to TDC →',
    );
  }
  if (a < 540) {
    return CycleGuidance(
      phase: 'Intake stroke',
      detail: 'The descending piston draws fresh charge past the open intake valve.',
      nextLabel: 'BDC at 540°',
      targetAngle: 540,
      stepLabel: 'Step to BDC →',
    );
  }
  return CycleGuidance(
    phase: 'Compression stroke',
    detail: 'Both valves are closed. The rising piston compresses the charge toward the next spark.',
    nextLabel: 'TDC at 720°',
    targetAngle: 720,
    stepLabel: 'Step to TDC →',
  );
}

String _deg(double value) => value == value.roundToDouble()
    ? value.round().toString()
    : value.toStringAsFixed(1);
