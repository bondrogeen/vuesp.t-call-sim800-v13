// GPIO example: click toggles the spare output on GPIO2.
on('btn_c', (gpio, value) => {
  $p2 = $p2 ? 0 : 1;
  log('btn_c', gpio, value, $p2);
});

on('btn_l', (gpio, value) => {
  log('btn_l', gpio, value);
});
