// Power the modem, wait for the network and send one SMS.
gsmPower(1);
wait(8s);
log('csq', gsmCsq(), 'reg', gsmReg());
smsSend('+70000000000', 'Hello from Vuesp');
log('gsm_demo done');
