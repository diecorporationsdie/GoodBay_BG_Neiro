#ifndef PROCESS_H
#define PROCESS_H

int process_one(const char *in_path, const char *out_path, int tol);
void onnx_seg_set_model(const char *path_or_name);

#endif