module.exports = grammar({
  name: 'axiom',

    extras: $ => [
        /\s/,
        $.comment,
    ],

    precedences: $ => [
        [
            'member',      // Position.x のようなドット参照
            'call',        // 関数呼び出し: foo()
            'try',         // try 式
            'not',         // 単項演算: not x, -x
            'cast',        // 型キャスト: x as f32
            'multiply',    // 乗除: * , /
            'add',         // 加減: + , -
            'compare',     // 比較: < , <= , ==
            'and',         // 論理積: &&
            'or',          // 論理和: ||
            'assignment'   // 左辺 = 右辺
        ]
    ],

    rules: {
    source_file: $ => repeat($._declaration),

    _declaration: $ => choice(
      $.component_declaration,
      $.entity_declaration,
      $.struct_declaration,
      $.error_declaration,
      $.function_declaration,
      $.extern_function_declaration,
      $.variable_declaration
    ),

    // --- データ構造 ---
    component_declaration: $ => seq('component', field('name', $.type_identifier), '{', repeat($.field_definition), '}'),
    entity_declaration: $ => seq('entity', field('name', $.type_identifier), '{', repeat(choice(seq($.type_identifier, ','), $.field_definition)), '}'),
    struct_declaration: $ => seq('struct', field('name', $.type_identifier), '{', repeat($.field_definition), '}'),
    error_declaration: $ => seq('error', field('name', $.type_identifier), '{', repeat(seq($.type_identifier, optional(','))), '}'),
    field_definition: $ => seq(field('name', $.identifier), ':', field('type', $._type), optional(',')),

    // --- 関数とロジック ---
    function_declaration: $ => seq(
      optional('pub'), 'fun', field('name', $.identifier),
        '(', field('parameters', optional($.parameter_list)), ')',
      optional(seq('->', field('return_type', choice('void', $._type)), optional(seq('||', field('error_type', $.type_identifier))))),
      field('body', $.block)
    ),

    extern_function_declaration: $ => seq(
      'extern', 'fun', field('name', $.identifier),
      '(', field('parameters', optional($.parameter_list)), ')',
      optional(seq('->', field('return_type', choice('void', $._type)), optional(seq('||', field('error_type', $.type_identifier))))),
      ';'
    ),

    parameter_list: $ => seq($.parameter, repeat(seq(',', $.parameter))),
    parameter: $ => seq(field('name', $.identifier), ':', field('type', $._type)),

    variable_declaration: $ => seq(
      choice('val', 'var'), field('name', $.identifier),
      optional(seq(':', field('type', $._type))),
      '=', field('value', $._expression),
      ';'
    ),

    // --- ステートメントと式 ---
    block: $ => seq('{', repeat(choice($._declaration, $._statement)), '}'),

    _statement: $ => choice(
      $.forEach_statement,
        $.spawn_statement,
        $.if_statement,
        $.while_statement,
        $.for_statement,
        $.break_statement,
        $.continue_statement,
        $.return_statement,
        $.expression_statement
    ),

    spawn_field_init: $ => seq(
      field('target', choice($.member_expression, $.identifier)),
      '=',
      field('value', $._expression)
    ),

    spawn_statement: $ => seq(
      'spawn',
      field('entity', $.type_identifier),
      '{',
      optional(seq(
        $.spawn_field_init,
        repeat(seq(',', $.spawn_field_init)),
        optional(',')
      )),
      '}',
      optional(';')
    ),

    forEach_statement: $ => seq(
      'forEach', field('target', $.type_identifier),
      optional(seq('where', field('condition', $._expression))),
      field('body', $.block)
    ),

        if_statement: $ => prec.right(seq(
            'if',
            field('condition', $._expression),
            field('consequence', $.block),
            optional(seq(
                'else',
                field('alternative', choice(
                    $.block,
                    $.if_statement
                ))
            ))
        )),


        while_statement: $ => seq(
          'while', field('condition', $._expression),
          field('body', $.block)
      ),

        break_statement: $ => seq('break', ';'),
        continue_statement: $ => seq('continue', ';'),

        for_statement: $ => seq(
            'for', '(',
            field('init', optional(choice($.variable_declaration, seq($._expression, ';')))),
            field('condition', optional($._expression)), ';',
            field('update', optional($._expression)),
            ')',
            field('body', $.block)
        ),

    return_statement: $ => seq('return', optional($._expression), ';'),

    expression_statement: $ => seq($._expression, ';'),

      _expression: $ => choice(
      $.assignment_expression,
      $.binary_expression,
      $.unary_expression,
      $.cast_expression,
          $.parenthesized_expression,
      $.try_expression,
        $.call_expression,
          $.struct_literal,
          $.array_literal,
          $.index_expression,
          $.identifier,
      $.number,
      $.member_expression
    ),

    assignment_expression: $ => prec.right('assignment', seq(
      field('left', choice($.identifier, $.member_expression, $.index_expression)),
        field('operator', choice('=', '+=', '-=', '*=', '/=')),
      field('right', $._expression)
    )),

    member_expression: $ => prec('member', seq(
      field('object', choice($.identifier, $.type_identifier, $.index_expression)),
      '.',
      field('property', choice($.identifier, $.type_identifier))
    )),

      call_expression: $ => prec('call', seq(
          field('function', choice($.identifier, $.member_expression)),
          field('arguments', $.argument_list)
      )),
      argument_list: $ => seq(
          '(',
          optional(seq(
              $._expression,
              repeat(seq(',', $._expression)),
              optional(',') // 末尾のカンマを許容
          )),
          ')'
      ),
      comment: $ => token(seq('//', /.*/)),

      // 配列型: [int32; 4], soa [Position; 1000], aos [RayHit; 64]
      array_type: $ => seq(
          optional(choice('soa', 'aos')),
          '[',
          field('element', $._type),
          ';',
          field('length', $.number),
          ']'
      ),
      // 構造体リテラル: Vec2 { x: 1.0, y: 2.0 }
      struct_field_init: $ => seq(
          field('name', $.identifier),
          ':',
          field('value', $._expression)
      ),
      struct_literal: $ => prec('call', seq(
          field('type', $.type_identifier),
          '{',
          optional(seq(
              $.struct_field_init,
              repeat(seq(',', $.struct_field_init)),
              optional(',')
          )),
          '}'
      )),

      // 配列リテラル: [1, 2, 3]
      array_literal: $ => seq(
          '[',
          optional(seq(
              $._expression,
              repeat(seq(',', $._expression)),
              optional(',') // 末尾カンマを許容
          )),
          ']'
      ),
      // インデックスアクセス: arr[i]
      index_expression: $ => prec('member', seq(
          field('array', $._expression),
          '[',
          field('index', $._expression),
          ']'
      )),

    try_expression: $ => prec('try', seq('try', field('expr', $._expression))),

    binary_expression: $ => choice(
      prec.left('or', seq($._expression, '||', $._expression)),
      prec.left('and', seq($._expression, '&&', $._expression)),
      prec.left('compare', seq($._expression, choice('<', '<=', '>', '>=', '==', '!='), $._expression)),
      prec.left('add', seq($._expression, choice('+', '-'), $._expression)),
      prec.left('multiply', seq($._expression, choice('*', '/', '%'), $._expression))
    ),

    unary_expression: $ => prec('not', seq(choice('not', '-'), $._expression)),

    cast_expression: $ => prec.left('cast', seq(
      field('value', $._expression),
      'as',
      field('type', $._type)
    )),

    // --- 組み込み型と識別子の厳格化 ---
      primitive_type: $ => choice(
          'i8', 'i16', 'i32', 'i64',
          'u8', 'u16', 'u32', 'u64',
          'f32', 'f64',
          'bool',
          'string'
      ),

    _type: $ => choice($.primitive_type, $.type_identifier, $.array_type),

    identifier: $ => /[a-z_][a-zA-Z0-9_]*/,
    type_identifier: $ => /[A-Z][a-zA-Z0-9_]*/,
    number: $ => /\d+(\.\d+)?/,
        parenthesized_expression: $ => seq('(', $._expression, ')'),
  }
});
