(module
  (func $main (export "_start")
    (local $i i64)
    (block $done
      (loop $top
        (local.set $i (i64.add (local.get $i) (i64.const 1)))
        (br_if $done (i64.eq (local.get $i) (i64.const 10000000000)))
        (br $top)))))
