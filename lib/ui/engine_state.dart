import 'dart:math' as math;
import 'dart:ui' show Offset;

const _states = [
  'Stopped',
  'Cranking',
  'Running',
  'Catching',
  'Coasting',
  'Failed',
];
const _reasons = [
  'None',
  'Weak voltage',
  'No spark',
  'Rich mixture',
  'Lean mixture',
  'Low compression',
  'Slow crank',
  'Timeout',
  'Overspeed',
  'Overrun fuel cut',
  'Mechanical stall',
  'Seizure / overheat',
  'Fouled plug',
  'Fuel starvation',
  'Knock damage',
  'Over-rev damage',
];
const _qualities = ['High', 'Balanced', 'Low'];
const cameraPresets = ['Whole', 'Chamber', 'Crank', 'Valvetrain', 'Timing'];
const cameraPresets2t = ['Whole', 'Chamber', 'Crankcase', 'Reed', 'Ports', 'Pipe'];
const partLabels4t = ['Crank', 'Rod', 'Piston', 'Housing', 'Valvetrain', 'Gears', 'Gas'];
const partLabels2t = ['Crank', 'Rod', 'Piston', 'Housing', 'Reed', 'Ports', 'Gas'];
const traceStep = 5;
const traceLength = 720 ~/ traceStep + 1;

int traceLengthForCycle(int cycleDeg) => cycleDeg ~/ traceStep + 1;

// Validated ranges of the configurable two-stroke (match EngineConfig).
const configBoreMin = 40.0, configBoreMax = 90.0;
const configStrokeMin = 40.0, configStrokeMax = 90.0;
const configRodMin = 80.0, configRodMax = 160.0;
const configCompressionMin = 6.0, configCompressionMax = 16.0;
const configExhaustMin = 80.0, configExhaustMax = 112.0;
const configTransferMin = 95.0, configTransferMax = 140.0;
const configReedMin = 2.5, configReedMax = 7.0;
const configMpsMin = 14.0, configMpsMax = 26.0;
const configPipeMin = 300.0, configPipeMax = 1800.0;
const configMinPinDepth = 18.0, configMinPortGap = 12.0;
const configCylindersMin = 1, configCylindersMax = 5;
// Tuned exhaust relations shared with EngineConfig / ExhaustPipe.
const configExhaustWaveSpeed = 500.0;
const configPipeHeaderFrac = .12, configPipeDiffuserFrac = .32;
const configPipeBellyFrac = .18, configPipeBaffleFrac = .22;
const configPipeStingerFrac = .16;
const configPipeTunedFrac =
    configPipeHeaderFrac + configPipeDiffuserFrac + configPipeBellyFrac +
    .5 * configPipeBaffleFrac;
const _stockDisplacementCc = 124.81704692344927;

/// Native BrakeLimit: 20% of total displacement above 150 cc for two-strokes.
double brakeLimitNm({
  required bool twoStroke,
  required double totalDisplacementCc,
}) => twoStroke && totalDisplacementCc > 150.0
    ? 0.20 * totalDisplacementCc
    : 16.0;

double engineDisplacementCc(double boreMm, double strokeMm) =>
    math.pi / 4 * boreMm * boreMm * strokeMm / 1000.0;

double engineClearanceCc(double boreMm, double strokeMm, double compression) =>
    engineDisplacementCc(boreMm, strokeMm) / (compression - 1.0);

/// Trapped compression from exhaust closure to TDC, matching Geometry2T.
double engineTrappedCompression(
  double boreMm,
  double strokeMm,
  double rodMm,
  double compression,
  double exhaustTiming,
) {
  final radius = strokeMm / 2;
  final area = math.pi * boreMm * boreMm / 4;
  final clearance = engineClearanceCc(boreMm, strokeMm, compression);
  double swept(double degrees) {
    final theta = degrees * math.pi / 180;
    final lateral = radius * math.sin(theta);
    return radius * (1 - math.cos(theta)) +
        rodMm -
        math.sqrt(math.max(0.0, rodMm * rodMm - lateral * lateral));
  }

  return (clearance + area * swept(360 - exhaustTiming) / 1000.0) / clearance;
}

String thermalStatusFor(double headTempK) => headTempK > 543.15
    ? 'Overheat'
    : headTempK > 515.0
    ? 'Hot'
    : headTempK > 330.0
    ? 'Normal'
    : 'Cold';

/// A two-stroke configuration draft. Clamped() mirrors EngineConfig::Clamped so
/// the UI never sends or displays a geometry the native solver rejects.
class EngineConfigValues {
  const EngineConfigValues({
    this.bore = 54.0,
    this.stroke = 54.5,
    this.rod = 105.0,
    this.compression = 11.853656254212979,
    this.exhaustTiming = 95.0,
    this.transferTiming = 118.0,
    this.reedLift = 4.0,
    this.cylinders = 1,
    this.maxMeanPistonSpeed = 21.0,
    this.pipeLength = 0.0,
  });

  final double bore, stroke, rod, compression;
  final double exhaustTiming, transferTiming, reedLift;
  final int cylinders;
  final double maxMeanPistonSpeed;
  /// Tuned length from port face to baffle-cone midpoint in mm; 0 = auto.
  final double pipeLength;

  EngineConfigValues copyWith({
    double? bore,
    double? stroke,
    double? rod,
    double? compression,
    double? exhaustTiming,
    double? transferTiming,
    double? reedLift,
    int? cylinders,
    double? maxMeanPistonSpeed,
    double? pipeLength,
  }) => EngineConfigValues(
    bore: bore ?? this.bore,
    stroke: stroke ?? this.stroke,
    rod: rod ?? this.rod,
    compression: compression ?? this.compression,
    exhaustTiming: exhaustTiming ?? this.exhaustTiming,
    transferTiming: transferTiming ?? this.transferTiming,
    reedLift: reedLift ?? this.reedLift,
    cylinders: cylinders ?? this.cylinders,
    maxMeanPistonSpeed: maxMeanPistonSpeed ?? this.maxMeanPistonSpeed,
    pipeLength: pipeLength ?? this.pipeLength,
  );

  static double _limit(double value, double lo, double hi) =>
      value.isFinite ? value.clamp(lo, hi).toDouble() : lo;

  EngineConfigValues clamped() {
    final b = _limit(bore, configBoreMin, configBoreMax);
    final s = _limit(stroke, configStrokeMin, configStrokeMax);
    final r = _limit(rod, configRodMin, configRodMax);
    final c = _limit(compression, configCompressionMin, configCompressionMax);
    var ex = _limit(exhaustTiming, configExhaustMin, configExhaustMax);
    var tr = _limit(transferTiming, configTransferMin, configTransferMax);
    if (tr < ex + configMinPortGap) {
      tr = math.min(configTransferMax, ex + configMinPortGap);
      if (tr < ex + configMinPortGap) ex = tr - configMinPortGap;
    }
    final reed = _limit(reedLift, configReedMin, configReedMax);
    final count = cylinders.clamp(configCylindersMin, configCylindersMax);
    final mps = _limit(maxMeanPistonSpeed, configMpsMin, configMpsMax);
    final pipe = pipeLength.isFinite
        ? (pipeLength <= 0.0
              ? 0.0
              : pipeLength.clamp(configPipeMin, configPipeMax).toDouble())
        : 0.0;
    return EngineConfigValues(
      bore: b,
      stroke: s,
      rod: r,
      compression: c,
      exhaustTiming: ex,
      transferTiming: tr,
      reedLift: reed,
      cylinders: count,
      maxMeanPistonSpeed: mps,
      pipeLength: pipe,
    );
  }

  bool sameAs(EngineConfigValues other) =>
      bore == other.bore &&
      stroke == other.stroke &&
      rod == other.rod &&
      compression == other.compression &&
      exhaustTiming == other.exhaustTiming &&
      transferTiming == other.transferTiming &&
      reedLift == other.reedLift &&
      cylinders == other.cylinders &&
      maxMeanPistonSpeed == other.maxMeanPistonSpeed &&
      pipeLength == other.pipeLength;

  Map<String, Object> toMap() => {
    'bore': bore,
    'stroke': stroke,
    'rod': rod,
    'compression': compression,
    'exhaustTiming': exhaustTiming,
    'transferTiming': transferTiming,
    'reedLift': reedLift,
    'cylinders': cylinders,
    'maxMeanPistonSpeed': maxMeanPistonSpeed,
    'pipeLength': pipeLength,
  };

  bool get isStock => sameAs(const EngineConfigValues());
  double get displacementCc => engineDisplacementCc(bore, stroke);
  double get totalDisplacementCc => displacementCc * cylinders;
  double get clearanceCc => engineClearanceCc(bore, stroke, compression);
  double get trappedCompression =>
      engineTrappedCompression(bore, stroke, rod, compression, exhaustTiming);
  double get exhaustDuration => 360 - 2 * exhaustTiming;
  double get transferDuration => 360 - 2 * transferTiming;
  double get portGap => transferTiming - exhaustTiming;

  // Mean-piston-speed rev ceiling and the tuned expansion chamber, matching
  // Geometry2T / ExhaustPipe. A 500 m/s hot-exhaust wave is assumed.
  double get cutRpm => maxMeanPistonSpeed * 30.0 / (stroke * 0.001);
  double get pipeDuration => 360 - 2 * exhaustTiming;
  bool get pipeIsAuto => pipeLength <= 0.0;
  double get autoPipeLengthMm =>
      configExhaustWaveSpeed *
      pipeDuration /
      (12.0 * (0.78 * cutRpm)) *
      1000.0;
  double get resolvedPipeLengthMm =>
      pipeIsAuto ? autoPipeLengthMm : pipeLength;
  double get pipePeakRpm =>
      configExhaustWaveSpeed *
      pipeDuration /
      (12.0 * resolvedPipeLengthMm * 0.001);
  double get pipeTotalMm => resolvedPipeLengthMm / configPipeTunedFrac;
  double get pipeHeaderMm => pipeTotalMm * configPipeHeaderFrac;
  double get pipeDiffuserMm => pipeTotalMm * configPipeDiffuserFrac;
  double get pipeBellyMm => pipeTotalMm * configPipeBellyFrac;
  double get pipeBaffleMm => pipeTotalMm * configPipeBaffleFrac;
  double get pipeStingerMm => pipeTotalMm * configPipeStingerFrac;
  double get acousticDiameterScale {
    final duration = (360.0 - 2.0 * exhaustTiming) / 170.0;
    return math.sqrt((displacementCc / _stockDisplacementCc) / duration);
  }

  double get pipeHeaderDiameterMm => 35.0 * acousticDiameterScale;
  double get pipeBellyDiameterMm => 105.0 * acousticDiameterScale;
  double get pipeStingerDiameterMm => 21.0 * acousticDiameterScale;

  // The crown stays at 160 mm unless a long rod/stroke needs pin-boss depth;
  // above 58 mm bore, 64 mm stroke or a raised crown the native renderer
  // rebuilds the outer shell and scales the crankcase, reed and inline pitch.
  double get pinHeightMm => rod + stroke / 2;
  double get crownY => math.max(160.0, pinHeightMm + configMinPinDepth);
  double get pinDepthMm => crownY - pinHeightMm;
  double get pistonHeightMm => crownY - 43.5 - stroke;
  double get chamberHeightMm => stroke / (compression - 1);
  double get rodRatio => rod / stroke;
  double get minTransfer => math.max(configTransferMin, exhaustTiming + configMinPortGap);
  double get maxRod => configRodMax;
  bool get fullShell => bore > 58.0 || stroke > 64.0 || crownY > 160.0;
}

class EnginePreset {
  const EnginePreset(this.name, this.values);
  final String name;
  final EngineConfigValues values;
}

const enginePresets = [
  EnginePreset('Stock', EngineConfigValues()),
  EnginePreset(
    'Enduro',
    EngineConfigValues(
      bore: 52,
      stroke: 56,
      rod: 110,
      compression: 11,
      exhaustTiming: 90,
      transferTiming: 114,
      reedLift: 4,
    ),
  ),
  EnginePreset(
    'Road',
    EngineConfigValues(
      bore: 56,
      stroke: 53,
      rod: 103,
      compression: 12.2,
      exhaustTiming: 97,
      transferTiming: 120,
      reedLift: 4,
    ),
  ),
  EnginePreset(
    'Race',
    EngineConfigValues(
      bore: 58,
      stroke: 54,
      rod: 104,
      compression: 12.8,
      exhaustTiming: 102,
      transferTiming: 124,
      reedLift: 4.5,
    ),
  ),
  EnginePreset(
    'TZM 150',
    EngineConfigValues(
      bore: 59,
      stroke: 54,
      rod: 110,
      compression: 9.5,
      exhaustTiming: 95,
      transferTiming: 118,
      reedLift: 4.5,
    ),
  ),
  EnginePreset(
    '250 MX',
    EngineConfigValues(
      bore: 66.4,
      stroke: 72,
      rod: 130,
      compression: 9,
      exhaustTiming: 90,
      transferTiming: 120,
      reedLift: 5,
    ),
  ),
];

String _name(List<String> names, int id, [String fallback = 'Unknown']) =>
    id >= 0 && id < names.length ? names[id] : fallback;

String strokeAt(num degrees, [int cycleDeg = 720]) {
  final angle = ((degrees % cycleDeg) + cycleDeg) % cycleDeg;
  if (cycleDeg == 360) {
    return angle < 180 ? 'Power / exhaust' : 'Transfer / compression';
  }
  return const [
    'Intake',
    'Compression',
    'Power',
    'Exhaust',
  ][(angle % 720) ~/ 180];
}

/// Focused local state of one cylinder in an inline two-stroke. Each module
/// has its own gas, crankcase, combustion and wear; the shaft is shared.
class CylinderReading {
  const CylinderReading({
    this.angleDeg = 0,
    this.pressureBar = 1.01325,
    this.caseBar = 1.01325,
    this.temperatureK = 293.15,
    this.volumeCc = 0,
    this.caseCc = 0,
    this.reedMm = 0,
    this.reedFlow = 0,
    this.transferFlow = 0,
    this.exhaustFlow = 0,
    this.spark = 0,
    this.burn = 0,
    this.wear = 0,
    this.fouling = 0,
    this.knockDamage = 0,
    this.overRevDamage = 0,
    this.heatDamage = 0,
    this.knocks = 0,
  });

  final double angleDeg, pressureBar, caseBar, temperatureK;
  final double volumeCc, caseCc;
  final double reedMm, reedFlow, transferFlow, exhaustFlow, spark, burn;
  final double wear, fouling, knockDamage, overRevDamage, heatDamage;
  final int knocks;

  double get worstDamage => math.max(
    wear,
    math.max(fouling, math.max(knockDamage, math.max(overRevDamage, heatDamage))),
  );
}

/// One native snapshot. Traces are never assembled from live polling samples.
class EngineControlsState {
  const EngineControlsState({
    this.rpm = 0,
    this.mechanicalIdle,
    this.idleScrew = .5,
    this.assembled = false,
    this.actualRpm = 0,
    this.throttleOpening = 0,
    this.throttleDemand = 0,
    this.throttleEpoch = -1,
    this.state = 0,
    this.paused = false,
    this.audioSupported = false,
    this.audioEnabled = true,
    this.audioAvailable = true,
    this.visibleMask = 127,
    this.angleDeg = 0,
    this.resolutionScaleLocked = false,
    this.busVolts = 0,
    this.currentAmps = 0,
    this.pressureBar = 0,
    this.meanRpm = 0,
    this.peakBar = 0,
    this.fault = 0,
    this.fires = 0,
    this.misses = 0,
    this.reason = 0,
    this.timeScale = 1,
    this.cameraPreset = -1,
    this.quality = -1,
    this.temperatureK,
    this.volumeCc,
    this.intakeMm,
    this.exhaustMm,
    this.pressureTrace = const [],
    this.engineId = 0,
    this.engineAvailable = 3,
    this.cycleDeg = 720,
    this.boreMm = 60,
    this.strokeMm = 80,
    this.rodMm = 120.4,
    this.compression = 8.5,
    this.trappedCompression = 8.5,
    this.minIdle = 900,
    this.maxIdle = 3000,
    this.caseBar = 1.01325,
    this.caseCc = 0,
    this.reedMm = 0,
    this.reedFlow = 0,
    this.transferFlow = 0,
    this.intakeFlow = 0,
    this.exhaustFlow = 0,
    this.transferAreaMm2 = 0,
    this.exhaustAreaMm2 = 0,
    this.caseTrace = const [],
    this.configBore = 54,
    this.configStroke = 54.5,
    this.configRod = 105,
    this.configCompression = 11.853656254212979,
    this.configExhaustTiming = 95,
    this.configTransferTiming = 118,
    this.configReedLift = 4,
    this.configMaxMeanPistonSpeed = 21,
    this.configPipeLength = 0,
    this.configStock = true,
    this.configCustom = false,
    this.headTempK = 293.15,
    this.wear = 0,
    this.fouling = 0,
    this.knockDamage = 0,
    this.overRevDamage = 0,
    this.heatDamage = 0,
    this.knocks = 0,
    this.cylinders = 1,
    this.configCylinders = 1,
    this.maxMeanPistonSpeed = 21,
    this.revLimitRpm = 0,
    this.pipeLengthMm = 0,
    this.pipePeakRpm = 0,
    this.pipeBar = 1.01325,
    this.returnPulseBar = 0,
    this.deliveryRatio = 0,
    this.trappingPct = 0,
    this.focusCylinder = 0,
    this.focusedAngleDeg = 0,
    this.cylinderReadings = const [],
    this.partAnchors = const [],
    this.partAnchorMask = 0,
    this.selectedPart = -1,
    this.selectedCylinder = 0,
    this.selectionGroupMask = 0,
    this.dimEndpoints = const [0, 0, 0, 0],
    this.dimValueMm = 0,
    this.dimValid = false,
  });

  // Null identifies a legacy, governor-only host. Screw travel is relative
  // to the preset's adjustment range, not the rider's throttle travel.
  final bool? mechanicalIdle;
  final double idleScrew;
  final bool assembled;
  final double rpm, actualRpm, angleDeg, timeScale;
  final double throttleOpening, throttleDemand;
  final int throttleEpoch;
  final double busVolts, currentAmps, pressureBar, meanRpm, peakBar;
  final double? temperatureK, volumeCc, intakeMm, exhaustMm;
  final int state, visibleMask, fault, fires, misses, reason;
  final int cameraPreset, quality;
  final bool paused, resolutionScaleLocked;
  final bool audioSupported, audioEnabled, audioAvailable;
  final List<double> pressureTrace;
  final int engineId, engineAvailable, cycleDeg;
  final double boreMm, strokeMm, rodMm;
  final double compression, trappedCompression;
  final double minIdle, maxIdle;
  final double caseBar, caseCc, reedMm;
  final double reedFlow, transferFlow, intakeFlow, exhaustFlow;
  final double transferAreaMm2, exhaustAreaMm2;
  final List<double> caseTrace;
  // Staged two-stroke configuration (applies to the two-stroke whichever
  // engine is currently selected).
  final double configBore, configStroke, configRod, configCompression;
  final double configExhaustTiming, configTransferTiming, configReedLift;
  final double configMaxMeanPistonSpeed, configPipeLength;
  final bool configStock, configCustom;
  // Persisted per-engine health. For multi-cylinder two-strokes these scalar
  // values describe the focused cylinder; cylinderReadings has every slot.
  final double headTempK, wear, fouling, knockDamage, overRevDamage, heatDamage;
  final int knocks;
  // Active engine cylinder count, fitted two-stroke config count, focused
  // cylinder and compact per-cylinder readings. Focus never changes physics.
  final int cylinders, configCylinders, focusCylinder;
  // Live exhaust-pipe wave and scavenging state (two-stroke).
  final double maxMeanPistonSpeed, revLimitRpm;
  final double pipeLengthMm, pipePeakRpm;
  final double pipeBar, returnPulseBar, deliveryRatio, trappingPct;
  final double focusedAngleDeg;
  final List<CylinderReading> cylinderReadings;
  // Normalised viewport points (0..1, origin top-left) per part group.
  final List<Offset> partAnchors;
  final int partAnchorMask;
  // Selection echo and ring-gap dimension (alpha.5). selectedPart=-1 means
  // nothing selected; selectionGroupMask flags related part ids. dimEndpoints
  // is [ax, ay, bx, by] in the same normalised top-left space as partAnchors.
  final int selectedPart, selectedCylinder, selectionGroupMask;
  final List<double> dimEndpoints;
  final double dimValueMm;
  final bool dimValid;

  bool partHasAnchor(int part) =>
      part >= 0 &&
      part < partAnchors.length &&
      (partAnchorMask & (1 << part)) != 0;
  Offset? partAnchor(int part) =>
      partHasAnchor(part) ? partAnchors[part] : null;

  EngineConfigValues get configValues => EngineConfigValues(
    bore: configBore,
    stroke: configStroke,
    rod: configRod,
    compression: configCompression,
    exhaustTiming: configExhaustTiming,
    transferTiming: configTransferTiming,
    reedLift: configReedLift,
    cylinders: configCylinders,
    maxMeanPistonSpeed: configMaxMeanPistonSpeed,
    pipeLength: configPipeLength,
  );

  double get brakeLimit => brakeLimitNm(
    twoStroke: isTwoStroke,
    totalDisplacementCc: totalDisplacementCc,
  );

  bool get isTwoStroke => engineId == 1;
  bool engineIsAvailable(int id) => (engineAvailable & (1 << id)) != 0;
  List<String> get cameraNames => isTwoStroke ? cameraPresets2t : cameraPresets;
  List<String> get partLabels => isTwoStroke ? partLabels2t : partLabels4t;
  String get engineName => isTwoStroke ? 'Two-stroke' : 'Four-stroke';
  double get displacementCc =>
      3.141592653589793 / 4 * (boreMm / 10) * (boreMm / 10) * (strokeMm / 10);
  double get totalDisplacementCc => isTwoStroke ? displacementCc * cylinders : displacementCc;
  double get focusedAngle => isTwoStroke ? focusedAngleDeg : angleDeg;
  CylinderReading? get focusedReading =>
      focusCylinder >= 0 && focusCylinder < cylinderReadings.length
          ? cylinderReadings[focusCylinder]
          : null;

  bool visible(int part) => (visibleMask & (1 << part)) != 0;
  bool get active => rpm > 0 && state >= 1 && state <= 3;
  bool get stalled => state == 5 && reason == 10;
  String get stateName => stalled ? 'Stalled' : _name(_states, state);
  String get reasonName => _name(_reasons, reason);
  String get qualityName => _name(_qualities, quality);
  String get cameraName => _name(cameraNames, cameraPreset, 'Custom');

  double get worstDamage => math.max(
    wear,
    math.max(
      fouling,
      math.max(knockDamage, math.max(overRevDamage, heatDamage)),
    ),
  );
  String get healthSummary {
    if ((state == 5 && reason >= 11 && reason <= 15) ||
        worstDamage >= 0.999) {
      return 'Failed';
    }
    if (worstDamage >= 0.6 || headTempK > 543.15) return 'Critical';
    if (worstDamage >= 0.25) return 'Worn';
    return 'Healthy';
  }

  String? get healthWarning {
    if (headTempK > 543.15) {
      return 'Head ${headTempK.round()} K · overheat, seizure risk';
    }
    if (headTempK > 515.0) return 'Head ${headTempK.round()} K · running hot';
    if (heatDamage >= 0.6) {
      return 'Heat damage ${(heatDamage * 100).round()}% · rebuild advised';
    }
    if (fouling >= 0.55) {
      return 'Plug fouling ${(fouling * 100).round()}% · weak spark';
    }
    if (wear >= 0.55) {
      return 'Ring wear ${(wear * 100).round()}% · low compression';
    }
    if (knockDamage >= 0.5) {
      return 'Knock damage ${(knockDamage * 100).round()}% · detonation';
    }
    if (overRevDamage >= 0.5) {
      return 'Over-rev damage ${(overRevDamage * 100).round()}%';
    }
    return null;
  }

  // StandardMessageCodec delivers List<Object?> or Float64List. Require the
  // exact complete cycle length so a partial or mismatched trace is rejected.
  static List<double> _trace(Object? raw, int expectedLength) {
    if (raw is! List || raw.length != expectedLength) return const [];
    final samples = <double>[];
    for (final point in raw) {
      if (point is! num || !point.isFinite || point < 0) return const [];
      samples.add(point.toDouble());
    }
    return samples;
  }

  static EngineControlsState fromMap(Object? map) {
    if (map is! Map) return const EngineControlsState();
    double? optional(String key) {
      final value = map[key];
      return value is num && value.isFinite ? value.toDouble() : null;
    }

    double number(String key, [double fallback = 0]) =>
        optional(key) ?? fallback;
    int integer(String key, [int fallback = 0]) => optional(key)?.toInt() ?? fallback;
    final engineId = integer('engineId') == 1 ? 1 : 0;
    // Cycle length belongs to the selected engine, not the reply order.
    final cycleDeg = engineId == 1 ? 360 : 720;
    final expected = traceLengthForCycle(cycleDeg);
    double unit(String key) => number(key).clamp(0.0, 1.0).toDouble();
    final angleDeg = number('angleDeg');
    final config = EngineConfigValues(
      bore: number('configBore', 54),
      stroke: number('configStroke', 54.5),
      rod: number('configRod', 105),
      compression: number('configCompression', 11.853656254212979),
      exhaustTiming: number('configExhaustTiming', 95),
      transferTiming: number('configTransferTiming', 118),
      reedLift: number('configReedLift', 4),
      cylinders: integer('configCylinders', 1).clamp(1, 5),
      maxMeanPistonSpeed: number('configMaxMeanPistonSpeed', 21),
      pipeLength: number('configPipeLength', 0),
    ).clamped();
    final activeCylinders = engineId == 1 ? integer('cylinders', 1).clamp(1, 5) : 1;
    final focusCylinder = integer('focusCylinder', 0).clamp(0, activeCylinders - 1);
    List<double>? column(String key) {
      if (engineId != 1) return null;
      final raw = map[key];
      if (raw is! List || raw.length < activeCylinders) return null;
      final values = <double>[];
      for (var i = 0; i < activeCylinders; i++) {
        final value = raw[i];
        if (value is! num || !value.isFinite) return null;
        values.add(value.toDouble());
      }
      return values;
    }

    final angles = column('cylinderAngles');
    final pressure = column('cylinderPressureBar');
    final casePressure = column('cylinderCaseBar');
    final temperature = column('cylinderTemperatureK');
    final volume = column('cylinderVolumeCc');
    final caseVolume = column('cylinderCaseCc');
    final reedMm = column('cylinderReedMm');
    final reedFlow = column('cylinderReedFlow');
    final transferFlow = column('cylinderTransferFlow');
    final exhaustFlow = column('cylinderExhaustFlow');
    final spark = column('cylinderSpark');
    final burn = column('cylinderBurn');
    final wearColumn = column('cylinderWear');
    final foulingColumn = column('cylinderFouling');
    final knockColumn = column('cylinderKnockDamage');
    final overRevColumn = column('cylinderOverRevDamage');
    final heatColumn = column('cylinderHeatDamage');
    final knocksColumn = column('cylinderKnocks');
    double at(List<double>? column, int index, double fallback) =>
        column != null ? column[index] : (index == 0 ? fallback : 0.0);
    final readings = <CylinderReading>[
      for (var i = 0; i < activeCylinders; i++)
        CylinderReading(
          angleDeg: angles != null
              ? angles[i]
              : i == 0
              ? angleDeg
              : (angleDeg + i * 360.0 / activeCylinders) % 360.0,
          pressureBar: at(pressure, i, number('pressureBar', 1.01325)),
          caseBar: at(casePressure, i, number('caseBar', 1.01325)),
          temperatureK: at(temperature, i, optional('temperatureK') ?? 293.15),
          volumeCc: at(volume, i, optional('volumeCc') ?? 0),
          caseCc: at(caseVolume, i, number('caseCc', 0)),
          reedMm: at(reedMm, i, number('reedMm', 0)),
          reedFlow: at(reedFlow, i, number('reedFlow', 0)),
          transferFlow: at(transferFlow, i, number('transferFlow', 0)),
          exhaustFlow: at(exhaustFlow, i, number('exhaustFlow', 0)),
          spark: at(spark, i, 0),
          burn: at(burn, i, 0),
          wear: at(wearColumn, i, unit('wear')),
          fouling: at(foulingColumn, i, unit('fouling')),
          knockDamage: at(knockColumn, i, unit('knockDamage')),
          overRevDamage: at(overRevColumn, i, unit('overRevDamage')),
          heatDamage: at(heatColumn, i, unit('heatDamage')),
          knocks: (knocksColumn != null
                  ? knocksColumn[i].round()
                  : i == 0
                  ? integer('knocks')
                  : 0)
              .clamp(0, 1000000),
        ),
    ];
    final focusedAngleDeg = engineId == 1
        ? optional('focusedAngleDeg') ?? readings[focusCylinder].angleDeg
        : angleDeg;
    List<Offset> anchors = const [];
    final rawAnchors = map['partAnchors'];
    if (rawAnchors is List && rawAnchors.length == 14) {
      final points = <Offset>[];
      for (var i = 0; i < 7; i++) {
        final x = rawAnchors[2 * i], y = rawAnchors[2 * i + 1];
        if (x is! num || y is! num || !x.isFinite || !y.isFinite) {
          points.clear();
          break;
        }
        points.add(Offset(x.toDouble(), y.toDouble()));
      }
      if (points.length == 7) anchors = List.unmodifiable(points);
    }
    List<double> dimEndpoints = const [0, 0, 0, 0];
    final rawDim = map['dimEndpoints'];
    if (rawDim is List && rawDim.length == 4) {
      final endpoints = <double>[];
      for (final value in rawDim) {
        if (value is! num || !value.isFinite) {
          endpoints.clear();
          break;
        }
        endpoints.add(value.toDouble());
      }
      if (endpoints.length == 4) dimEndpoints = List.unmodifiable(endpoints);
    }
    final rawDimValid = map['dimValid'];
    return EngineControlsState(
      rpm: number('rpm'),
      mechanicalIdle: map['mechanicalIdle'] is bool ? map['mechanicalIdle'] as bool : null,
      idleScrew: number('idleScrew', .5).clamp(0.0, 1.0),
      assembled: engineId == 1 && map['assembled'] == true,
      actualRpm: number('actualRpm'),
      throttleOpening: number('throttleOpening').clamp(0.0, 1.0),
      throttleDemand: number('throttleDemand').clamp(0.0, 1.0),
      throttleEpoch: integer('throttleEpoch', -1),
      state: integer('state'),
      paused: map['paused'] == true,
      audioSupported: map['audioEnabled'] is bool || map['audioAvailable'] is bool,
      audioEnabled: map['audioEnabled'] != false,
      audioAvailable: map['audioAvailable'] != false,
      visibleMask: integer('visibleMask', 127),
      angleDeg: angleDeg,
      resolutionScaleLocked: map['resolutionScaleLocked'] == true,
      busVolts: number('busVolts'),
      currentAmps: number('currentAmps'),
      pressureBar: number('pressureBar'),
      meanRpm: number('meanRpm'),
      peakBar: number('peakBar'),
      fault: integer('fault'),
      fires: integer('fires'),
      misses: integer('misses'),
      reason: integer('reason'),
      timeScale: optional('timeScale') ?? 1,
      cameraPreset: integer('cameraPreset', -1),
      quality: integer('quality', -1),
      temperatureK: optional('temperatureK'),
      volumeCc: optional('volumeCc'),
      intakeMm: optional('intakeMm'),
      exhaustMm: optional('exhaustMm'),
      pressureTrace: _trace(map['pressureTrace'], expected),
      engineId: engineId,
      engineAvailable: integer('engineAvailable', 3),
      cycleDeg: cycleDeg,
      boreMm: number('boreMm', engineId == 1 ? 54 : 60),
      strokeMm: number('strokeMm', engineId == 1 ? 54.5 : 80),
      rodMm: number('rodMm', engineId == 1 ? 105 : 120.4),
      compression: number('compression', engineId == 1 ? 11.853656254212979 : 8.5),
      trappedCompression: number('trappedCompression', engineId == 1 ? 7.610739046096411 : 8.5),
      minIdle: number('minIdle', engineId == 1 ? 1000 : 900),
      maxIdle: number('maxIdle', 3000),
      caseBar: number('caseBar', 1.01325),
      caseCc: number('caseCc', 0),
      reedMm: number('reedMm', 0),
      reedFlow: number('reedFlow', 0),
      transferFlow: number('transferFlow', 0),
      intakeFlow: number('intakeFlow', 0),
      exhaustFlow: number('exhaustFlow', 0),
      transferAreaMm2: number('transferAreaMm2', 0),
      exhaustAreaMm2: number('exhaustAreaMm2', 0),
      caseTrace: engineId == 1 ? _trace(map['caseTrace'], expected) : const [],
      configBore: config.bore,
      configStroke: config.stroke,
      configRod: config.rod,
      configCompression: config.compression,
      configExhaustTiming: config.exhaustTiming,
      configTransferTiming: config.transferTiming,
      configReedLift: config.reedLift,
      configMaxMeanPistonSpeed: config.maxMeanPistonSpeed,
      configPipeLength: config.pipeLength,
      configCylinders: config.cylinders,
      configStock: map['configStock'] != false && config.isStock,
      configCustom: map['configCustom'] == true,
      maxMeanPistonSpeed: optional('maxMeanPistonSpeed') ?? config.maxMeanPistonSpeed,
      revLimitRpm: optional('revLimitRpm') ??
          (engineId == 1 ? config.cutRpm : 4200.0),
      pipeLengthMm: optional('pipeLengthMm') ?? config.resolvedPipeLengthMm,
      pipePeakRpm: optional('pipePeakRpm') ?? config.pipePeakRpm,
      pipeBar: number('pipeBar', 1.01325).clamp(0.0, 1000.0).toDouble(),
      returnPulseBar: number('returnPulseBar').clamp(-1000.0, 1000.0).toDouble(),
      deliveryRatio: number('deliveryRatio').clamp(0.0, 3.0).toDouble(),
      trappingPct: number('trappingPct').clamp(0.0, 100.0).toDouble(),
      headTempK: number('headTempK', 293.15).clamp(0.0, 2000.0).toDouble(),
      wear: unit('wear'),
      fouling: unit('fouling'),
      knockDamage: unit('knockDamage'),
      overRevDamage: unit('overRevDamage'),
      heatDamage: unit('heatDamage'),
      knocks: integer('knocks').clamp(0, 1000000),
      cylinders: activeCylinders,
      focusCylinder: focusCylinder,
      focusedAngleDeg: focusedAngleDeg,
      cylinderReadings: readings,
      partAnchors: anchors,
      partAnchorMask: anchors.isEmpty ? 0 : integer('partAnchorMask'),
      selectedPart: integer('selectedPart', -1),
      selectedCylinder: integer('selectedCylinder', 0),
      selectionGroupMask: integer('selectionGroupMask', 0),
      dimEndpoints: dimEndpoints,
      dimValueMm: number('dimValueMm', 0),
      dimValid: rawDimValid == true || (rawDimValid is num && rawDimValid != 0),
    );
  }
}
