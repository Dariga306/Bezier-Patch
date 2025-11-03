#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include <fstream>
#include <sstream>
#include <iostream>

using namespace std;
using glm::vec3;
using glm::mat4;
struct Vertex {
    vec3 pos;
    vec3 color;
};

vec3 ctrl[4][4], ctrl_default[4][4], patchCenter(0.0f);
int tessRes = 10, selectedIndex = 0, winW = 1000, winH = 700;
float yaw = 45, pitch = -20, distanceCam = 4, moveDelta = 0.05f;
bool dragging = false;
double lastX = 0, lastY = 0;
GLuint vaoPatch = 0, vboPatch = 0, vaoCtrl = 0, vboCtrl = 0, shaderProgram = 0, flatShader = 0;
GLuint vaoAxes = 0, vboAxes = 0, vaoSel = 0, vboSel = 0;

float B(int i, float t) {
    switch(i) {
        case 0: return (1-t) * (1-t) * (1-t);
        case 1: return 3 * t * (1-t) * (1-t);
        case 2: return 3 * t * t * (1-t);
        case 3: return t * t * t;
    }
    return 0;
}
vec3 evalPatch(float u, float v) {
    vec3 p(0.0f);
    for(int i = 0; i < 4; i++) {
        float bu = B(i, u);
        for(int j = 0; j < 4; j++) {
            float bv = B(j, v);
            p += ctrl[i][j] * (bu * bv);
        }
    }
    return p;
}
vector<Vertex> buildPatchMesh(int res, vec3 lightPos, vec3 camPos) {
    vector<vec3> grid((res + 1) * (res + 1));
    for(int iu = 0; iu <= res; iu++) {
        float u = float(iu) / res;
        for(int iv = 0; iv <= res; iv++) {
            float v = float(iv) / res;
            grid[iu * (res + 1) + iv] = evalPatch(u, v);
        }
    }
    vector<Vertex> verts;
    for(int iu = 0; iu < res; iu++) {
        for(int iv = 0; iv < res; iv++) {
            vec3 p00 = grid[iu * (res + 1) + iv];
            vec3 p10 = grid[(iu + 1) * (res + 1) + iv];
            vec3 p01 = grid[iu * (res + 1) + (iv + 1)];
            vec3 p11 = grid[(iu + 1) * (res + 1) + (iv + 1)];
            vec3 e1 = p10 - p00;
            vec3 e2 = p01 - p00;
            vec3 n = glm::normalize(glm::cross(e1, e2));
            vec3 ld = glm::normalize(lightPos - (p00 + p10 + p01) / 3.0f);
            float diff = max(glm::dot(n, ld), 0.0f);
            vec3 c = vec3(0.7, 0.5, 0.3) * diff + vec3(0.05);
            verts.push_back({p00, c});
            verts.push_back({p10, c});
            verts.push_back({p01, c});
            e1 = p11 - p10;
            e2 = p01 - p10;
            n = glm::normalize(glm::cross(e1, e2));
            ld = glm::normalize(lightPos - (p10 + p11 + p01) / 3.0f);
            diff = max(glm::dot(n, ld), 0.0f);
            c = vec3(0.7, 0.5, 0.3) * diff + vec3(0.05);
            verts.push_back({p10, c});
            verts.push_back({p11, c});
            verts.push_back({p01, c});
        }
    }
    return verts;
}
void uploadPatchMesh(const vector<Vertex>& m) {
    if(!vaoPatch) {
        glGenVertexArrays(1, &vaoPatch);
        glGenBuffers(1, &vboPatch);
    }
    glBindVertexArray(vaoPatch);
    glBindBuffer(GL_ARRAY_BUFFER, vboPatch);
    glBufferData(GL_ARRAY_BUFFER, m.size() * sizeof(Vertex), m.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));
    glBindVertexArray(0);
}
GLuint compileShader(GLenum t, const char* s) {
    GLuint id = glCreateShader(t);
    glShaderSource(id, 1, &s, nullptr);
    glCompileShader(id);
    int ok;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if(!ok) {
        char buf[512];
        glGetShaderInfoLog(id, 512, nullptr, buf);
        cerr << buf << endl;
    }
    return id;
}
const char*vsSrc="#version 330 core\nlayout(location=0)in vec3 a;layout(location=1)in vec3 c;uniform mat4 m,v,p;out vec3 C;void main(){gl_Position=p*v*m*vec4(a,1);C=c;}";
const char*fsSrc="#version 330 core\nin vec3 C;out vec4 o;void main(){o=vec4(C,1);}";
const char*vs2="#version 330 core\nlayout(location=0)in vec3 a;uniform mat4 m,v,p;void main(){gl_Position=p*v*m*vec4(a,1);gl_PointSize=8;}";
const char*fs2="#version 330 core\nuniform vec3 u;out vec4 o;void main(){o=vec4(u,1);}";
void buildShaders() {
    GLuint v = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    shaderProgram = glCreateProgram();
    glAttachShader(shaderProgram, v);
    glAttachShader(shaderProgram, f);
    glLinkProgram(shaderProgram);
    {
        int ok;
        glGetProgramiv(shaderProgram, GL_LINK_STATUS, &ok);
        if(!ok) {
            char buf[512];
            glGetProgramInfoLog(shaderProgram, 512, nullptr, buf);
            cerr << "Link error: " << buf << endl;
        }
    }
    glDeleteShader(v);
    glDeleteShader(f);
    v = compileShader(GL_VERTEX_SHADER, vs2);
    f = compileShader(GL_FRAGMENT_SHADER, fs2);
    flatShader = glCreateProgram();
    glAttachShader(flatShader, v);
    glAttachShader(flatShader, f);
    glLinkProgram(flatShader);
    {
        int ok;
        glGetProgramiv(flatShader, GL_LINK_STATUS, &ok);
        if(!ok) {
            char buf[512];
            glGetProgramInfoLog(flatShader, 512, nullptr, buf);
            cerr << "Link error (flat): " << buf << endl;
        }
    }
    glDeleteShader(v);
    glDeleteShader(f);
}
void uploadCtrl() {
    vector<vec3> pts;
    for(int j = 0; j < 4; j++)
        for(int i = 0; i < 4; i++)
            pts.push_back(ctrl[i][j]);
    if(!vaoCtrl) {
        glGenVertexArrays(1, &vaoCtrl);
        glGenBuffers(1, &vboCtrl);
    }
    glBindVertexArray(vaoCtrl);
    glBindBuffer(GL_ARRAY_BUFFER, vboCtrl);
    glBufferData(GL_ARRAY_BUFFER, pts.size() * sizeof(vec3), pts.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vec3), (void*)0);
    glBindVertexArray(0);
}
void initAxes() {
    if(vaoAxes) return;
    float a[18] = {
        0, 0, 0,  0.6f, 0, 0,
        0, 0, 0,  0, 0.6f, 0,
        0, 0, 0,  0, 0, 0.6f
    };
    glGenVertexArrays(1, &vaoAxes);
    glGenBuffers(1, &vboAxes);
    glBindVertexArray(vaoAxes);
    glBindBuffer(GL_ARRAY_BUFFER, vboAxes);
    glBufferData(GL_ARRAY_BUFFER, sizeof(a), a, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void*)0);
    glBindVertexArray(0);
}
void initSelectedBuffer() {
    if(vaoSel) return;
    glGenVertexArrays(1, &vaoSel);
    glGenBuffers(1, &vboSel);
    glBindVertexArray(vaoSel);
    glBindBuffer(GL_ARRAY_BUFFER, vboSel);
    vec3 tmp = ctrl[selectedIndex % 4][selectedIndex / 4];
    glBufferData(GL_ARRAY_BUFFER, sizeof(vec3), &tmp, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void*)0);
    glBindVertexArray(0);
}
void drawAxes(mat4& m, mat4& v, mat4& p) {
    glUseProgram(flatShader);
    glUniformMatrix4fv(glGetUniformLocation(flatShader, "m"), 1, GL_FALSE, glm::value_ptr(m));
    glUniformMatrix4fv(glGetUniformLocation(flatShader, "v"), 1, GL_FALSE, glm::value_ptr(v));
    glUniformMatrix4fv(glGetUniformLocation(flatShader, "p"), 1, GL_FALSE, glm::value_ptr(p));
    glBindVertexArray(vaoAxes);
    glUniform3f(glGetUniformLocation(flatShader, "u"), 1, 0, 0);
    glDrawArrays(GL_LINES, 0, 2);
    glUniform3f(glGetUniformLocation(flatShader, "u"), 0, 1, 0);
    glDrawArrays(GL_LINES, 2, 2);
    glUniform3f(glGetUniformLocation(flatShader, "u"), 0, 0, 1);
    glDrawArrays(GL_LINES, 4, 2);
    glBindVertexArray(0);
}
void computeCenter() {
    vec3 mn(1e9f), mx(-1e9f);
    for(int i = 0; i < 4; i++)
        for(int j = 0; j < 4; j++) {
            mn = glm::min(mn, ctrl[i][j]);
            mx = glm::max(mx, ctrl[i][j]);
        }
    patchCenter = (mn + mx) * 0.5f;
}
void setDefaultPoints() {
    float p[16][3] = {
        {-1.5f, -1.5f, 0}, {-0.5f, -1.5f, 0}, {0.5f, -1.5f, 0}, {1.5f, -1.5f, 0},
        {-1.5f, -0.5f, 0}, {-0.5f, -0.5f, 1.2f}, {0.5f, -0.5f, 1.2f}, {1.5f, -0.5f, 0},
        {-1.5f, 0.5f, 0}, {-0.5f, 0.5f, 1.2f}, {0.5f, 0.5f, 1.2f}, {1.5f, 0.5f, 0},
        {-1.5f, 1.5f, 0}, {-0.5f, 1.5f, 0}, {0.5f, 1.5f, 0}, {1.5f, 1.5f, 0}
    };
    for(int j = 0; j < 4; j++)
        for(int i = 0; i < 4; i++) {
            ctrl[i][j] = vec3(p[j*4+i][0], p[j*4+i][1], p[j*4+i][2]);
            ctrl_default[i][j] = ctrl[i][j];
        }
}
void computeMats(mat4& m, mat4& v, mat4& p, vec3& cam) {
    m = glm::translate(mat4(1), -patchCenter);
    float cx = distanceCam * cos(glm::radians(pitch)) * sin(glm::radians(yaw));
    float cz = distanceCam * cos(glm::radians(pitch)) * cos(glm::radians(yaw));
    float cy = distanceCam * sin(glm::radians(pitch));
    cam = vec3(cx, cy, cz) + patchCenter;
    v = glm::lookAt(cam, patchCenter, vec3(0, 1, 0));
    p = glm::perspective(glm::radians(45.0f), (float)winW/winH, 0.1f, 100.0f);
}
void scroll(GLFWwindow*, double, double y) {
    distanceCam -= y * 0.2f;
    if(distanceCam < 0.3f)
        distanceCam = 0.3f;
}
void mouseBtn(GLFWwindow*, int b, int a, int) {
    if(b == GLFW_MOUSE_BUTTON_LEFT) {
        if(a == GLFW_PRESS) {
            dragging = true;
            glfwGetCursorPos(glfwGetCurrentContext(), &lastX, &lastY);
        } else {
            dragging = false;
        }
    }
}
void cursor(GLFWwindow*, double x, double y) {
    if(dragging) {
        float dx = x - lastX;
        float dy = y - lastY;
        yaw += dx * 0.2f;
        pitch -= dy * 0.2f;
        if(pitch > 89) pitch = 89;
        if(pitch < -89) pitch = -89;
        lastX = x;
        lastY = y;
    }
}
void key(GLFWwindow*, int k, int, int a, int) {
    if(a != GLFW_PRESS && a != GLFW_REPEAT)
        return;
    if(k == GLFW_KEY_TAB) {
        selectedIndex = (selectedIndex + 1) % 16;
        initSelectedBuffer();
    } else if(k == GLFW_KEY_BACKSPACE) {
        selectedIndex = (selectedIndex + 15) % 16;
        initSelectedBuffer();
    }
    int i = selectedIndex % 4;
    int j = selectedIndex / 4;
    if(k == GLFW_KEY_RIGHT)  ctrl[i][j].x += moveDelta;
    if(k == GLFW_KEY_LEFT)   ctrl[i][j].x -= moveDelta;
    if(k == GLFW_KEY_UP)     ctrl[i][j].y += moveDelta;
    if(k == GLFW_KEY_DOWN)   ctrl[i][j].y -= moveDelta;
    if(k == GLFW_KEY_PAGE_UP)    ctrl[i][j].z += moveDelta;
    if(k == GLFW_KEY_PAGE_DOWN)  ctrl[i][j].z -= moveDelta;
    if(k == GLFW_KEY_EQUAL || k == GLFW_KEY_KP_ADD)  tessRes = min(64, tessRes + 1);
    if(k == GLFW_KEY_MINUS || k == GLFW_KEY_KP_SUBTRACT)  tessRes = max(1, tessRes - 1);
    if(k == GLFW_KEY_R) {
        for(int a2 = 0; a2 < 4; a2++)
            for(int b2 = 0; b2 < 4; b2++)
                ctrl[a2][b2] = ctrl_default[a2][b2];
        yaw = 45;
        pitch = -20;
        distanceCam = 4;
    }
    if(k == GLFW_KEY_W) distanceCam -= 0.1f;
    if(k == GLFW_KEY_S) distanceCam += 0.1f;
    uploadCtrl();
}
int main() {
    if(!glfwInit())
        return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* w = glfwCreateWindow(winW, winH, "Bezier Patch", NULL, NULL);
    if(!w) {
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(w);
    if(!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        glfwTerminate();
        return -1;
    }
    glfwSetScrollCallback(w, scroll);
    glfwSetMouseButtonCallback(w, mouseBtn);
    glfwSetCursorPosCallback(w, cursor);
    glfwSetKeyCallback(w, key);
    setDefaultPoints();
    buildShaders();
    uploadCtrl();
    initAxes();
    initSelectedBuffer();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_PROGRAM_POINT_SIZE);
    while(!glfwWindowShouldClose(w)) {
        glfwGetFramebufferSize(w, &winW, &winH);
        if(winH == 0) winH = 1;
        glViewport(0, 0, winW, winH);
        glClearColor(0.12f, 0.12f, 0.12f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        mat4 m, v, p;
        vec3 cam;
        computeCenter();
        computeMats(m, v, p, cam);
        vec3 light = cam + glm::normalize(patchCenter - cam) * 0.5f;
        auto mesh = buildPatchMesh(tessRes, light, cam);
        uploadPatchMesh(mesh);
        glUseProgram(shaderProgram);
        glUniformMatrix4fv(glGetUniformLocation(shaderProgram, "m"), 1, GL_FALSE, glm::value_ptr(m));
        glUniformMatrix4fv(glGetUniformLocation(shaderProgram, "v"), 1, GL_FALSE, glm::value_ptr(v));
        glUniformMatrix4fv(glGetUniformLocation(shaderProgram, "p"), 1, GL_FALSE, glm::value_ptr(p));
        glBindVertexArray(vaoPatch);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)mesh.size());
        glBindVertexArray(0);
        glUseProgram(flatShader);
        glUniformMatrix4fv(glGetUniformLocation(flatShader, "m"), 1, GL_FALSE, glm::value_ptr(m));
        glUniformMatrix4fv(glGetUniformLocation(flatShader, "v"), 1, GL_FALSE, glm::value_ptr(v));
        glUniformMatrix4fv(glGetUniformLocation(flatShader, "p"), 1, GL_FALSE, glm::value_ptr(p));
        glBindVertexArray(vaoCtrl);
        glUniform3f(glGetUniformLocation(flatShader, "u"), 1, 1, 0);
        glPointSize(8);
        glDrawArrays(GL_POINTS, 0, 16);
        glBindVertexArray(0);
        vec3 sel = ctrl[selectedIndex % 4][selectedIndex / 4];
        glBindBuffer(GL_ARRAY_BUFFER, vboSel);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vec3), &sel);

        glUseProgram(flatShader);
        glBindVertexArray(vaoSel);
        glUniform3f(glGetUniformLocation(flatShader, "u"), 0, 1, 1);
        glDisable(GL_DEPTH_TEST);
        glPointSize(12);
        glDrawArrays(GL_POINTS, 0, 1);
        glEnable(GL_DEPTH_TEST);
        glPointSize(1);
        glBindVertexArray(0);

        drawAxes(m, v, p);
        glfwSwapBuffers(w);
        glfwPollEvents();
    }
    if(vaoPatch) glDeleteVertexArrays(1, &vaoPatch);
    if(vboPatch) glDeleteBuffers(1, &vboPatch);
    if(vaoCtrl) glDeleteVertexArrays(1, &vaoCtrl);
    if(vboCtrl) glDeleteBuffers(1, &vboCtrl);
    if(vaoAxes) glDeleteVertexArrays(1, &vaoAxes);
    if(vboAxes) glDeleteBuffers(1, &vboAxes);
    if(vaoSel) glDeleteVertexArrays(1, &vaoSel);
    if(vboSel) glDeleteBuffers(1, &vboSel);
    if(shaderProgram) glDeleteProgram(shaderProgram);
    if(flatShader) glDeleteProgram(flatShader);
    glfwTerminate();
    return 0;
}
