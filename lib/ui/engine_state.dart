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
];
const _qualities = ['Growth', 'Conserve', 'Autophagy'];
const cameraPresets = ['Whole', 'Chamber', 'Crank', 'Valvetrain', 'Timing'];
const traceStep = 5;
const traceLength = 720 ~/ traceStep + 1;

String strokeAt(num degrees) => const [
  'Intake',
  'Compression',
  'Power',
  'Exhaust',
][(degrees % 720) ~/ 180];

/// One native snapshot. The trace is never assembled from live polling samples.
class EngineControlsState {
  const EngineControlsState({
    this.rpm = 0,
    this.actualRpm = 0,
    this.state = 0,
    this.paused = false,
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
  });

  final double rpm, actualRpm, angleDeg, timeScale;
  final double busVolts, currentAmps, pressureBar, meanRpm, peakBar;
  final double? temperatureK, volumeCc, intakeMm, exhaustMm;
  final int state, visibleMask, fault, fires, misses, reason;
  final int cameraPreset, quality;
  final bool paused, resolutionScaleLocked;
  final List<double> pressureTrace;

  bool visible(int part) => (visibleMask & (1 << part)) != 0;
  bool get active => rpm > 0 && state >= 1 && state <= 3;
  String get stateName => _name(_states, state);
  String get reasonName => _name(_reasons, reason);
  String get qualityName => _name(_qualities, quality);
  String get cameraName => _name(cameraPresets, cameraPreset, 'Custom');

  static String _name(List<String> names, int id, [String fallback = 'Unknown']) =>
      id >= 0 && id < names.length ? names[id] : fallback;

  // StandardMessageCodec delivers a List<Object?> or a Float64List. Reject
  // partial cycles and invalid points rather than drawing a misleading line.
  static List<double> _trace(Object? raw) {
    if (raw is! List || raw.length != traceLength) return const [];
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

    double number(String key) => optional(key) ?? 0;
    int integer(String key, [int fallback = 0]) => optional(key)?.toInt() ?? fallback;
    return EngineControlsState(
      rpm: number('rpm'),
      actualRpm: number('actualRpm'),
      state: integer('state'),
      paused: map['paused'] == true,
      visibleMask: integer('visibleMask', 127),
      angleDeg: number('angleDeg'),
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
      pressureTrace: _trace(map['pressureTrace']),
    );
  }
}
