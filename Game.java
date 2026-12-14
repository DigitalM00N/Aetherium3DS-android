package org.aetherium;
import android.app.*;
import android.content.*;
import android.content.res.*;
import android.graphics.*;
import android.media.*;
import android.os.*;
import android.view.*;
import android.widget.*;
import android.text.InputFilter;
import java.util.concurrent.*;
import java.util.concurrent.locks.LockSupport;

public class Game extends Activity implements Runnable {
 static {System.loadLibrary("game");}
 native void init(AssetManager am,String dir);
 native boolean step(Bitmap b,int keys,int x,int y);
 native void save();
 native int audio();
 volatile boolean paused=true,done;
 volatile CountDownLatch picker;
 volatile android.net.Uri selected;
 protected void onActivityResult(int request,int result,Intent data){
  if(request==55&&picker!=null){
   selected=result==RESULT_OK&&data!=null?data.getData():null;
   picker.countDown();
  }else super.onActivityResult(request,result,data);
 }
 Bitmap pick(){
  selected=null;picker=new CountDownLatch(1);
  runOnUiThread(new Runnable(){public void run(){
   try{startActivityForResult(new Intent(Intent.ACTION_GET_CONTENT).setType("image/*"),55);}
   catch(Exception e){picker.countDown();}
  }});
  try{
   picker.await();
   if(selected==null)return null;
   BitmapFactory.Options opt=new BitmapFactory.Options();
   opt.inJustDecodeBounds=true;
   java.io.InputStream in=getContentResolver().openInputStream(selected);
   try{BitmapFactory.decodeStream(in,null,opt);}finally{in.close();}
   opt.inSampleSize=1;opt.inJustDecodeBounds=false;
   while(Math.max(opt.outWidth,opt.outHeight)/opt.inSampleSize>1600)opt.inSampleSize*=2;
   in=getContentResolver().openInputStream(selected);
   try{return BitmapFactory.decodeStream(in,null,opt);}finally{in.close();}
  }catch(Exception e){return null;}
 }
 Thread worker;
 Board board;
 Bitmap display=Bitmap.createBitmap(400,480,Bitmap.Config.ARGB_8888);
 Bitmap back=Bitmap.createBitmap(400,480,Bitmap.Config.ARGB_8888);
 ConcurrentLinkedQueue<Integer> events=new ConcurrentLinkedQueue<Integer>();
 int x,y,held;
 SoundPool pool;
 MediaPlayer music;
 int[] sounds=new int[13];
 protected void onCreate(Bundle b){
  super.onCreate(b);
  board=new Board();setContentView(board);
  pool=new SoundPool(8,AudioManager.STREAM_MUSIC,0);
  setVolumeControlStream(AudioManager.STREAM_MUSIC);
  try{
   int k=1;
   for(String n:"pick drop click combine discover fizzle remove hint earn rumble spell hit".split(" ")){
    AssetFileDescriptor f=getAssets().openFd("audio/"+n+".wav");
    sounds[k++]=pool.load(f,1);f.close();
   }
   AssetFileDescriptor f=getAssets().openFd("audio/music.wav");
   MediaPlayer m=new MediaPlayer();
   m.setDataSource(f.getFileDescriptor(),f.getStartOffset(),f.getLength());
   f.close();m.prepare();m.setLooping(true);music=m;
  }catch(Exception ignored){}
  worker=new Thread(null,this,"Aetherium",4194304);worker.start();
 }
 protected void onResume(){super.onResume();paused=false;}
 protected void onPause(){paused=true;events.clear();super.onPause();}
 protected void onDestroy(){done=true;worker.interrupt();super.onDestroy();}
 public void onBackPressed(){events.offer(2);events.offer(0);}
 public void run(){
  synchronized(Game.class){
   init(getAssets(),getFilesDir().getAbsolutePath());
   while(!done){
    if(paused){
     save();held=0;
     if(music!=null)music.pause();
     while(paused&&!done)LockSupport.parkNanos(20000000);
     continue;
    }
    long start=System.nanoTime();
    Integer e=events.poll();
    if(e!=null){
     held=e&8191;
     if(held==4096){x=(e>>13)&511;y=e>>>22;}
    }
    if(!step(back,held,x,y)){
     runOnUiThread(new Runnable(){public void run(){finish();}});
     break;
    }
    synchronized(board){Bitmap temp=display;display=back;back=temp;}
    board.postInvalidate();
    int s=audio();
    if(music!=null){
     float v=(s>>16)*.01f;
     music.setVolume(v,v);
     if(!music.isPlaying())music.start();
    }
    if((s&255)>0){
     float v=((s>>8)&255)*.01f;
     pool.play(sounds[s&255],v,v,1,0,1);
    }
    LockSupport.parkNanos(16666667-(System.nanoTime()-start));
   }
   save();pool.release();if(music!=null)music.release();
  }
 }
 String prompt(final String hint,final String initial,final int limit,final int ru){
  final CountDownLatch latch=new CountDownLatch(1);
  final String[] result={null};
  runOnUiThread(new Runnable(){public void run(){
   if(done){latch.countDown();return;}
   final EditText field=new EditText(Game.this);
   field.setSingleLine();field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(limit)});
   field.setText(initial);field.selectAll();
   AlertDialog d=new AlertDialog.Builder(Game.this).setTitle(hint).setView(field)
    .setNegativeButton(ru!=0?"Отмена":"Cancel",null).setPositiveButton("OK",new DialogInterface.OnClickListener(){
     public void onClick(DialogInterface d,int w){result[0]=field.getText().toString();}
    }).create();
   d.setOnDismissListener(new DialogInterface.OnDismissListener(){
    public void onDismiss(DialogInterface d){latch.countDown();}
   });
   d.show();
  }});
  try{latch.await();}catch(InterruptedException ignored){}
  return result[0];
 }
 class Board extends View {
  Paint p=new Paint();
  String[] labels={"L","↑","R","X","Y","START","←","↓","→","B","A","SELECT"};
  int[] masks={16,256,32,4,8,64,1024,512,2048,2,1,128};
  float scale,ox,oy;
  int active;
  Board(){super(Game.this);setLayerType(LAYER_TYPE_SOFTWARE,null);}
  protected void onSizeChanged(int w,int h,int oldW,int oldH){
   scale=Math.min(w/400f,h/660f);ox=(w-scale*400)/2;oy=(h-scale*660)/2;
  }
  protected synchronized void onDraw(Canvas c){
   c.drawColor(0xff191316);c.translate(ox,oy);c.scale(scale,scale);
   c.drawBitmap(display,new Rect(0,0,400,240),new Rect(0,0,400,240),null);
   c.drawBitmap(display,new Rect(0,240,320,480),new Rect(0,248,400,548),null);
   p.setAntiAlias(true);p.setTextAlign(Paint.Align.CENTER);p.setFakeBoldText(true);
   for(int i=0;i<12;i++){
    float a=400f*(i%6)/6,b=554+i/6*52;
    RectF r=new RectF(a+3,b+2,a+64,b+49);
    p.setColor(0xff987047);c.drawRoundRect(r,9,9,p);
    r.inset(1,1);p.setColor(active==masks[i]?0xff996333:0xff39261f);c.drawRoundRect(r,8,8,p);
    p.setTextSize(i%6==5?12:21);p.setColor(0xffffdda1);
    c.drawText(labels[i],a+33,b+(i%6==5?30:33),p);
   }
  }
  public boolean onTouchEvent(MotionEvent e){
   float a=(e.getX()-ox)/scale,b=(e.getY()-oy)/scale;
   switch(e.getActionMasked()){
    case MotionEvent.ACTION_DOWN:
     if(a<0||a>=400)return true;
     if(b>=248&&b<548)active=4096;
     else if(b>=554&&b<658)active=masks[(int)(b-554)/52*6+(int)(a*6/400)];
     else return true;
     break;
    case MotionEvent.ACTION_MOVE:
     if(active!=4096)return true;
     break;
    case MotionEvent.ACTION_UP:case MotionEvent.ACTION_CANCEL: active=0;break;
    default:return true;
   }
   int q=active;
   if(q==4096)q|=(Math.max(0,Math.min(319,(int)(a*.8f)))<<13)|(Math.max(0,Math.min(239,(int)((b-248)*.8f)))<<22);
   if(e.getActionMasked()!=MotionEvent.ACTION_MOVE||events.size()<2)events.offer(q);
   return true;
  }
 }
}
