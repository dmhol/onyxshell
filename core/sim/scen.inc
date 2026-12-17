static void p3(World&x,int ms){for(int i=0;i<3;i++)x.after(ms+i*120,[]{w->press3();});}
static int scen(int c,char**v){ std::string k=c>1?v[1]:""; auto boot=[](World&x){p3(x,1500);};
 auto game=[boot](World&x){boot(x);x.after(2500,[]{w->launch();});};          // гра на екрані ~3,7 с
 std::map<std::string,std::pair<std::function<void(World&)>,double>> S;
 S["game_sleep"]={[=](World&x){game(x);x.after(5000,[]{w->power();});x.after(8000,[]{w->power();});p3(x,9000);},12};
 S["menu_sleep"]={[=](World&x){game(x);x.after(5000,[]{w->home();});x.after(8000,[]{w->power();});x.after(12000,[]{w->power();});p3(x,12400);},17};
 S["menu_sleep_twice"]={[=](World&x){game(x);x.after(5000,[]{w->home();});x.after(8000,[]{w->power();});x.after(12000,[]{w->power();});x.after(13100,[]{w->power();});x.after(17000,[]{w->power();});p3(x,18500);},22};
 S["lock_mash"]={[=](World&x){game(x);x.after(5000,[]{w->power();});x.after(7000,[]{w->power();});for(int i=0;i<8;i++)x.after(7800+i*180,[]{w->power();});x.after(13000,[]{if(w->asleep)w->power();});p3(x,14500);},19};
 S["menu_no_game"]={[=](World&x){boot(x);x.after(3000,[]{w->power();});x.after(6000,[]{w->power();});p3(x,7000);},10};
 if(S.count(k))return run(S[k].first,S[k].second,true,k.c_str());
 if(k=="rand"){ int seed=atoi(v[2]);bool lock=seed%4!=0,ov=seed%10!=9; return run([=](World&x){x.lockOn=lock;x.ovl=ov;game(x);auto r=std::make_shared<std::mt19937>(seed);auto t=std::make_shared<int>(5000); for(int i=0;i<60;i++){*t+=(*r)()%3==0?(*r)()%2500:(*r)()%350;int a=(*r)()%100; x.after(*t,[a]{if(a<34)w->power();else if(a<54)w->home();else if(a<88){w->press3();w->press3();w->press3();}else if(a<96)w->launch();else w->gameDies();});} x.after(*t+6000,[]{if(w->asleep)w->power();}); },0+5+60*.6+20,c>3,("випадковий "+std::to_string(seed)).c_str()); }
 return 2; }
