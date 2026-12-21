#pragma once
// Panel slots are deliberately separate from VST3 parameter order.
constexpr int width=758,height=632;
struct Dial{int id;const char* label;};
constexpr Dial grid[]={
 {3,"WAVE"},{0,"PITCH"},{2,"MIX"},{1,"DETUNE"}, {14,"WAVE"},{13,"RATE"},{15,"DEPTH"},
 {5,"FREQ 1"},{6,"RES 1"},{9,"FREQ 2"},{10,"RES 2"}, {17,"WAVE"},{16,"RATE"},{18,"DEPTH"},
 {7,"ALIAS"},{8,"REDUX"},{11,"GAIN"},{31,"VOL"}, {20,"WAVE"},{19,"RATE"},{21,"DEPTH"}
};
constexpr int slots=sizeof(grid)/sizeof(grid[0]);
static_assert(slots==21,"Stargazer front panel");
constexpr int dialX(int j){return 65+(j%7)*102+((j%7)>=4?16:0);}
constexpr int dialY(int j){return 198+(j/7)*136+76;}
constexpr int switchX(int j){return 558+j*100;}
constexpr int switchID(int j){return j?35:4;}
constexpr int hit(int x,int y){
 for(int j=0;j<2;j++)
  if(x>=switchX(j)&&x<switchX(j)+86&&y>=14&&y<48)return switchID(j);
 for(int j=0;j<slots;j++)
  if(x>=dialX(j)-47&&x<dialX(j)+47&&y>=dialY(j)-53&&y<dialY(j)+50)return grid[j].id;
 return -1;
}
constexpr int division(int i){return i==13?28:i==16?29:i==19?30:-1;}
// Increasing degradation means a lower sample rate or bit depth.
// In locked mode a clockwise turn selects faster tempo divisions.
double turn(int i,double value){
 if(i==7||i==8)return 1-value;
 if(i>=28&&i<=30)return limit((1-value)*12./11.);
 return value;
}
double fromTurn(int i,double value){
 value=limit(value);
 return i>=28&&i<=30?1-value*11./12.:turn(i,value);
}
