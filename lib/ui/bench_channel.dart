import 'dart:convert';

import 'package:flutter/services.dart';

const _controls = MethodChannel('engine/controls');

/// A command's reply belongs to that operation, not to the telemetry poll.
Future<Map<String, dynamic>> benchCommand(String op,
    [Map<String, dynamic> args = const {}]) async {
  final body = await _controls.invokeMethod<String>('benchCommand', {
    'json': jsonEncode({...args, 'op': op}),
  });
  final data = jsonDecode(body ?? 'null');
  if (data is! Map<String, dynamic> || data['ok'] != true) {
    throw StateError(data is Map && data['error'] is String
        ? data['error'] as String
        : 'No response from the workshop.');
  }
  return data;
}
