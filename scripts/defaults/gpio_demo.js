// Blink the spare output on GPIO2 three times.
$u0 = 0;
while ($u0 < 3) {
  $p2 = 1;
  wait(300ms);
  $p2 = 0;
  wait(300ms);
  $u0 = $u0 + 1;
}
log('gpio_demo done');
